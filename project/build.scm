(define-module (project build)
  #:use-module (ice-9 control)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 format)
  #:use-module (ice-9 futures)
  #:use-module (ice-9 match)
  #:use-module (ice-9 optargs)
  #:use-module (ice-9 regex)
  #:use-module (ice-9 string-fun)
  #:use-module (ice-9 textual-ports)
  #:use-module (ice-9 threads)
  #:use-module (oop goops)
  #:use-module (project file-system)
  #:use-module (project graph sort)
  #:use-module (project oop)
  #:use-module (project subprocess)
  #:use-module (project utils list)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-43)
  #:use-module (srfi srfi-9)
  #:use-module (system base compile)
  #:export (<buildable>
            always-build?
            build
            builddir
            clean!
            inputs-of
            install!
            install-location
            install-permissions
            install/strip!
            invoke
            make-build-error
            make-wrapped-string
            output-of
            parallel-jobs
            require
            reset!
            srcdir
            uninstall!))


;;; Configurations.
(define srcdir (make-parameter 'not-a-dir))
(define builddir (make-parameter 'not-a-dir))

(define parallel-jobs
  (make-parameter (current-processor-count)))

(define (timestamp-of file)
  (stat:mtime (stat file)))

(define string-not-null?
  (negate string-null?))

;; Records
(define-record-type <wrapped-string>
  (make-wrapped-string string)
  wrapped-string?
  (string unwrap-string))

(define progress
  (let ((output-mtx (make-mutex)))
    (lambda (header text)
      (with-mutex output-mtx
        (format (current-output-port) "\t~a\n" header)
        (display text (current-output-port))))))

(define (invoke/parallel header program args stdout)
  (match (list (pipe) (pipe))
    (((output-in . output-out)
      (error-in . error-out))
     (let ((status (popen program args
                          #:output (or stdout output-out)
                          #:error error-out)))
       (when stdout
         (close stdout))
       (close output-out)
       (close error-out)
       (let ((output (get-string-all output-in))
             (error (get-string-all error-in)))
         (progress header (string-append output error)))
       (close output-in)
       (close error-in)
       status))))

(define (invoke/serial header program args stdout)
  (progress header "")
  (popen program args
         #:output (or stdout (current-output-port))))

(define* (invoke% header args stdout)
  (apply
   (if (> (parallel-jobs) 1)
       invoke/parallel
       invoke/serial)
   (list header (car args) (cdr args) stdout)))

(define (sanitize-arguments args)
  (filter string-not-null?
          (append-map
           (lambda (arg)
             (if (wrapped-string? arg)
                 (list (unwrap-string arg))
                 (string-split arg #\space)))
           (flatten args))))

(define* (invoke header args #:key stdout)
  (let ((args (sanitize-arguments args)))
    (match (invoke% header args stdout)
      ((or (_ . status) status)
       (unless (and=> (status:exit-val status)
                      (cut = EXIT_SUCCESS <>))
         (raise-exception
          (make-exception
           (make-build-error)
           (make-exception-with-message "Program invokation failed")
           (make-exception-with-origin header)
           (make-exception-with-irritants (string-join args " " 'infix)))))))))

;;; Exceptions.
(define-exception-type &build-error &external-error
  make-build-error
  build-error?)

(define (&missing-file! file)
  (raise-exception
   (make-exception
    (make-external-error)
    (make-exception-with-irritants file)
    (make-exception-with-message
     "Missing required file"))))

;;; Classes.
(define-project-class <buildable> ()
  (inputs
   #:accessor inputs-of
   #:init-value '()
   #:init-keyword #:inputs
   #:type list?)
  (output
   #:accessor output-of
   #:init-value #f
   #:init-keyword #:output)
  (install-location
   #:getter install-location
   #:init-value #f
   #:init-keyword #:install-location)
  (enabled?
   #:getter enabled?
   #:init-value #t
   #:init-keyword #:enabled?))

(define-method (always-build? (this <buildable>))
  #f)

(define-method (initialize (this <buildable>) initargs)
  (next-method)

  (set! (inputs-of this)
        (map-in-order
         (lambda (input)
           (cond
            ((string? input)
             (if (absolute-file-name? input)
                 input
                 (string-append (srcdir) "/" input)))
            (else input)))
         (inputs-of this)))

  (let ((output (output-of this)))
    (when (and (string? output) (not (absolute-file-name? output)))
      (set! (output-of this)
            (string-append (builddir) "/" output)))))

(define-method (write (this <buildable>) port)
  (format port "#<<~a> ~a>"
          (class-of this)
          (output-of this)))

(define-method (install/strip! (lst <list>))
  (for-each install/strip! lst))

(define current-traversal (make-parameter #f))

(define-method (require (file <string>))
  '())

(define-method (require (this <buildable>))
  (cond
   ((not (enabled? this)) '())
   ((hash-ref (current-traversal) this) '())
   (else
    (hash-set! (current-traversal) this #t)
    (cons
     (cons this (inputs-of this))
     (append-map require (inputs-of this))))))

(define (print-build-errors errors)
  (format (current-error-port)
          "Build failed with ~a error~:p:\n\t" (length errors))
  (for-each
   (lambda (error)
     (print-exception (current-error-port) #f
                      (exception-kind error)
                      (exception-args error)))
   errors))

;;; This is really not the best scheduler you will see in your lifetime.  But
;;; hey, it works.
;;;
;;; Not only is this primitive scheduler spawning a lots of thread, it does not
;;; even honor the (parallel-jobs) parameter.
;;;
;;; Using (ice-9 futures) is a no go because it will either deadlock, or starve
;;; the threads because of waiting on subprocesses.
;;;
;;; Using (fibers) is a no go because it it not in main Guile.  Furthermore,
;;; Fibers does not support waiting on PID, so the same starvation for waiting
;;; on subprocesses will happen.
;;;
;;; There is one possibility to have something better than this primitive
;;; scheduling, and that is (parallel), which could be merged onto this project.
;;; However, (parallel) does not support PID for the moment and rely on libev.
;;; If PID could be supported and epoll(2) is used directly instead of libev,
;;; then (parallel) could be used.
(define (schedule/parallel graphes)
  (let ((errors
         (append-map join-thread
                     (map
                      (lambda (graph)
                        (begin-thread
                         (let/ec return
                           (vector-for-each
                            (lambda (_ buildables)
                              (define threads
                                (map
                                 (lambda (buildable)
                                   (begin-thread
                                    (with-exception-handler
                                        (lambda (exn)
                                          exn)
                                      (lambda ()
                                        (maybe-build buildable)
                                        #f)
                                      #:unwind? #t)))
                                 buildables))
                              (define errors
                                (filter exception? (map join-thread threads)))
                              (unless (null? errors)
                                (return errors)))
                            graph)
                           '())))
                      graphes))))
    (if (null? errors)
        #t
        (begin
          (print-build-errors errors)
          #f))))

(define (schedule/serial graphes)
  (for-each
   (lambda (graph)
     (vector-for-each
      (lambda (_ buildables)
        (false-if-exception
         (for-each maybe-build buildables)))
      graph))
   graphes))

(define-method (require (stuffs <list>))
  (parameterize ((current-traversal (make-hash-table)))
    (let* ((forest (append-map require stuffs))
           (graphes (topological-sort forest identity raise-exception)))
      (if (> (parallel-jobs) 1)
          (schedule/parallel graphes)
          (schedule/serial graphes)))))

(define-generic build)

(define-method (maybe-build (this <buildable>))

  (define (%build)
    (mkdir-p (dirname (output-of this)))
    (build this))

  (when (enabled? this)
    (if (always-build? this)
        (%build)
        (let ((inputs (inputs-of this))
              (output (output-of this)))
          (if (not (file-exists? output))
              (%build)
              (let ((input-timestamp
                     (apply max (map timestamp-of (map output-of inputs))))
                    (output-timestamp
                     (timestamp-of output)))
                (when (> input-timestamp output-timestamp)
                  (%build))))))))

(define-method (maybe-build (file <string>))
  (unless (file-exists? file)
    (&missing-file! file))
  #t)

;;; For an input file on the filesystem the output is the file itself.
(define-method (output-of (file <string>))
  file)

;;; Never clear an input file.
(define-method (clean! (file <string>))
  #f)

(define-method (clean! (this <buildable>))
  (for-each clean! (inputs-of this))
  (let ((file (output-of this)))
    (when (file-exists? file)
      (format (current-output-port)
              "\tRM\t~a\n" file)
      (false-if-exception (delete-file file)))))

(define-method (clean! (stuffs <list>))
  (for-each clean! stuffs))


;;; Install methods.
(define-method (install-permissions (this <buildable>))
  #o444)

(define-method (install! (file <string>) (into-directory <string>) (permission <number>))
  (if (file-exists? file)
      (let ((target (string-append into-directory "/"
                                   (basename file))))
        (mkdir-p into-directory)
        (format (current-output-port) "\tINSTALL\t~a\n" target)
        (copy-file file target)
        (chmod target permission))
      (&missing-file! file)))

(define-method (install! (this <string>) (into-directory <string>))
  (install! this into-directory #o444))

(define-method (install! (this <buildable>))
  (and=> (and (enabled? this) (output-of this))
         (lambda (output)
           (install! output
                     (install-location this)
                     (install-permissions this)))))

(define-method (install! (stuffs <list>))
  (for-each install! stuffs))

(define-method (install! (stuffs <list>) (into-directory <string>) (permissions <number>))
  (for-each (cut install! <> into-directory permissions) stuffs))


;;; Uinstall methods.
(define-method (uninstall! (file <string>) (into-directory <string>))
  (let ((target (string-append into-directory "/" (basename file))))
    (format (current-output-port) "\tUNINSTALL\t~a\n" target)
    (false-if-exception (delete-file target))))

(define-method (uninstall! (this <buildable>))
  (and=> (and (enabled? this) (output-of this))
         (lambda (output)
           (uninstall! output (install-location this)))))

(define-method (uninstall! (stuffs <list>))
  (for-each uninstall! stuffs))

(define-method (uninstall! (stuffs <list>) (into-directory <string>))
  (for-each (cut uninstall! <> into-directory) stuffs))
