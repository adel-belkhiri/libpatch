(define-module (.configure build)
  #:use-module (.configure glob)
  #:use-module (.configure oop)
  #:use-module (.configure utils)
  #:use-module (oop goops)
  #:use-module (ice-9 control)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 format)
  #:use-module (ice-9 match)
  #:use-module (ice-9 optargs)
  #:use-module (ice-9 regex)
  #:use-module (ice-9 string-fun)
  #:use-module (ice-9 textual-ports)
  #:use-module (ice-9 threads)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-9)
  #:use-module (srfi srfi-26)
  #:use-module (system base compile)
  #:export (build-command?
            base-cflags
            base-cppflags
            base-ldflags
            base-libs
            builddir
            c++-binary
            c++-toolchain
            c-binary
            c-toolchain
            clean!
            generate-file
            guile-module
            install!
            manpage
            parallel-build?
            require
            reset!
            srcdir))

;;; Configurations.
(define base-cppflags (make-parameter '()))
(define base-cflags (make-parameter
                     '("-O2" "-g" "-Wall" "-Wextra" "-Werror")))
(define base-ldflags (make-parameter '()))
(define base-libs (make-parameter '()))

(define srcdir (make-parameter 'not-a-dir))
(define builddir (make-parameter 'not-a-dir))
(define c-toolchain (make-parameter "cc"))
(define c++-toolchain (make-parameter "c++"))

(define parallel-build? (make-parameter #t))

(define diagnostics-color
  (if (isatty? (current-output-port))
      "-fdiagnostics-color=always"
      "-fdiagnostics-color=never"))

(define (make-file-converter suffix)
  (lambda (file)
    (let ((k (string-rindex file #\.)))
      (string-append
       (substring/shared file 0 k)
       suffix))))

(define ->.o (make-file-converter ".o"))
(define ->.d (make-file-converter ".d"))
(define ->.go (make-file-converter ".go"))

(define (timestamp-of file)
  (stat:mtime (stat file)))

(define string-not-null?
  (negate string-null?))

(define (flatten lst)
  (let loop ((new-lst '())
             (rest lst))
    (if (null? rest)
        (reverse new-lst)
        (let ((elem (car rest)))
          (loop
           (cond
            ((null? elem) new-lst)
            ((pair? elem)
             (append (reverse (flatten elem)) new-lst))
            (else (cons elem new-lst)))
           (cdr rest))))))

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
  (let ((real-args
         (filter string-not-null?
                 (append-map
                  (lambda (arg)
                    (if (wrapped-string? arg)
                        (list (unwrap-string arg))
                        (string-split arg #\space)))
                  args))))
    (apply
     (if (parallel-build?)
         invoke/parallel
         invoke/serial)
     (list
      header
      (car real-args)
      (cdr real-args)
      stdout))))

(define* (invoke header args #:key stdout)
  (match (invoke% header (flatten args) stdout)
    ((or (_ . status) status)
     (unless (and=> (status:exit-val status)
                    (cut = EXIT_SUCCESS <>))
       (raise-exception
        (make-exception
         (make-build-error)))))))

;;; Exceptions.
(define-exception-type &build-error &error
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
(define-configure-class <buildable> ()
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
   #:init-keyword #:enabled?)
  (state
   #:accessor state-of
   #:init-value 'void)
  (lock
   #:getter lock-of
   #:init-thunk make-mutex))

(define-configure-class <generate-file> (<buildable>))

(define-method (build (this <generate-file>)
                      (inputs <list>)
                      (output <string>))
  (invoke (format #f "GEN\t~a" output)
          (append inputs (list output))))

(define-method (initialize (this <generate-file>) initargs)
  (next-method)
  (set! (inputs-of this)
        (map
         (lambda (input)
           (cond
            ((string? input)
             (string-append (srcdir) "/" input))
            (else input)))
         (inputs-of this))))

(define-configure-class <manpage> (<buildable>)
  (highlight?
   #:getter manpage-highlight?
   #:init-value #f
   #:init-keyword #:highlight?
   #:type boolean?))

(define-method (initialize (this <manpage>) initargs)
  (next-method)
  (set! (inputs-of this)
        (map
         (cut string-append (srcdir) "/" <>)
         (inputs-of this)))
  (set! (output-of this)
        (string-append (builddir) "/" (output-of this))))

(define-method (build (this <manpage>)
                      (inputs <list>)
                      (output <string>))
  (mkdir-p (dirname output))
  (invoke (format #f "MAN\t~a" output)
          (list "emacs"
                (car inputs)
                "--quick"
                "--batch"
                (make-wrapped-string
                 (format #f "--eval=
(progn
  (require 'ox-man)
  (setq org-man-source-highlight ~a)
  (setq make-backup-files nil)
  (org-export-to-file 'man \"~a\"))
"
                         (if (manpage-highlight? this) 't 'nil)
                         output)))))

(define-configure-class <guile-module> (<buildable>)
  (load-paths
   #:getter guile-module-load-paths
   #:init-value '()
   #:init-keyword #:load-paths
   #:type list?)
  (extensions-path
   #:getter guile-module-extensions-path
   #:init-value '()
   #:init-keyword #:extensions-path
   #:type list?))

(define-method (initialize (module <guile-module>) initargs)
  (next-method)
  (set! (inputs-of module)
        (map
         (lambda (input)
           (cond
            ((string? input)
             (string-append (srcdir) "/" input))
            (else input)))
         (inputs-of module)))
  (set! (output-of module)
        (string-replace-substring
         (->.go (find string? (inputs-of module)))
         (srcdir) (builddir))))

(define-method (build (this <guile-module>)
                      (input <string>)
                      (output <string>))
  (invoke (string-append "GUILD\t" output)
          (list "guild"
                "compile"
                (map (cut list "-L" <>)
                     (guile-module-load-paths this))
                "-o" output
                input)
          #:stdout the-null-port))

(define-method (build (this <guile-module>)
                      (input <list>)
                      (output <string>))
  (build this (find string? input) output))

(define-configure-class <c-object> (<buildable>)
  (cppflags
   #:getter c-object-cppflags
   #:init-value '()
   #:init-keyword #:cppflags
   #:type list?)
  (cflags
   #:getter c-object-cflags
   #:init-value '()
   #:init-keyword #:cflags
   #:type list?)
  (pic?
   #:getter c-object-pic?
   #:init-value #f
   #:init-keyword #:pic?
   #:type boolean?))

(define header-regex
  (make-regexp "[^ ]+\\.h"))

(define-method (initialize (this <c-object>) . initargs)
  (next-method)
  (let ((dependencies-file (->.d (output-of this))))
    (when (file-exists? dependencies-file)
      (set!
       (inputs-of this)
       (append
        (inputs-of this)
        (call-with-input-file dependencies-file
          (lambda (port)
            (let loop ((dependencies '()))
              (let ((line (get-line port)))
                (if (eof-object? line)
                    dependencies
                    (loop
                     (let ((m (regexp-exec header-regex line)))
                       (if m
                           (cons (match:substring m) dependencies)
                           dependencies)))))))))))))

(define-method (toolchain-of (_ <c-object>))
  (c-toolchain))

(define-method (toolchain-name-of (_ <c-object>))
  "CC")

(define-method (build (this <c-object>)
                      (input <string>)
                      (output <string>))
  (mkdir-p (dirname output))
  (invoke (format #f "~a\t~a" (toolchain-name-of this) output)
          (match-glob input
            (("*.c" "*.cpp")
             (list (toolchain-of this)
                   (c-object-cppflags this) "-MMD"
                   diagnostics-color
                   (c-object-cflags this)
                   (if (c-object-pic? this) "-fPIC" "")
                   "-c"
                   "-o"
                   output
                   input))
            (("*.S" "*.s")
             (list (toolchain-of this) diagnostics-color
                   "-c" "-o" output input))
            (else
             (raise-exception
              (make-exception
               (make-programming-error)
               (make-exception-with-irritants input)
               (make-exception-with-message
                "Unrecognized input for C object")))))))

(define-method (build (this <c-object>)
                      (inputs <list>)
                      (output <string>))
  (let ((true-input
         (let/ec return
           (for-each
            (lambda (input)
              (match-glob input
                (("*.c" "*.S" "*.s" "*.cpp")
                 (return input))
                (else #f)))
            inputs)
           #f)))
    (if true-input
        (build this true-input output)
        (raise-exception
         (make-exception
          (make-programming-error)
          (make-exception-with-irritants inputs)
          (make-exception-with-message
           "No valid inputs for C object"))))))

(define-configure-class <c++-object> (<c-object>))

(define-method (toolchain-of (_ <c++-object>))
  (c++-toolchain))

(define-method (toolchain-name-of (_ <c++-object>))
  "CXX")

(define-configure-class <c-binary> (<buildable>)
  (external-dependencies
   #:accessor c-binary-external-dependencies
   #:init-value '()
   #:init-keyword #:external-dependencies
   #:type list?)
  (cppflags
   #:accessor c-binary-cppflags
   #:init-value '()
   #:init-keyword #:cppflags
   #:type list?)
  (cflags
   #:accessor c-binary-cflags
   #:init-value '()
   #:init-keyword #:cflags
   #:type list?)
  (ldflags
   #:accessor c-binary-ldflags
   #:init-value '()
   #:init-keyword #:ldflags
   #:type list?)
  (libs
   #:accessor c-binary-libs
   #:init-value '()
   #:init-keyword #:libs
   #:type list?)
  (library?
   #:getter c-binary-library?
   #:init-value #f
   #:init-keyword #:library?
   #:type boolean?)
  (shared?
   #:getter c-binary-shared?
   #:init-value #t
   #:init-keyword #:shared?
   #:type boolean?))

(define (make-dependencies-flags-getter . types)
  (lambda (bin)
    (append-map
     (lambda (dep)
       (append-map
        (lambda (type)
          (string-split
           (assq-ref dep type)
           #\space))
        types))
     (c-binary-external-dependencies bin))))

(define dependencies-cppflags
  (make-dependencies-flags-getter 'cflags-only-I))

(define dependencies-cflags
  (make-dependencies-flags-getter 'cflags-only-other))

(define dependencies-ldflags
  (make-dependencies-flags-getter 'libs-only-L 'libs-only-other))

(define dependencies-libs
  (make-dependencies-flags-getter 'libs-only-l))

(define-method (initialize (bin <c-binary>) initargs)
  (next-method)
  (set! (c-binary-external-dependencies bin)
        (filter (negate unspecified?)
                (c-binary-external-dependencies bin)))
  (set! (c-binary-cppflags bin)
        (append
         (base-cppflags)
         (dependencies-cppflags bin)
         (c-binary-cppflags bin)))
  (set! (c-binary-cflags bin)
        (append
         (base-cflags)
         (dependencies-cflags bin)
         (c-binary-cflags bin)))
  (set! (c-binary-ldflags bin)
        (append
         (base-ldflags)
         (dependencies-ldflags bin)
         (c-binary-ldflags bin)))
  (set! (c-binary-libs bin)
        (append
         (base-libs)
         (dependencies-libs bin)
         (c-binary-libs bin)))
  (set! (inputs-of bin)
        (map
         (match-lambda
           ((? string? input)
            (let* ((input (string-append (srcdir) "/" input))
                   (output (string-replace-substring
                            (->.o input) (srcdir) (builddir))))
              (c-object
               (inputs (list input))
               (output output)
               (cppflags (c-binary-cppflags bin))
               (cflags (c-binary-cflags bin))
               (pic? (c-binary-shared? bin)))))
           (((? string? input) cflags)
            (let* ((input (string-append (srcdir) "/" input))
                   (output (string-replace-substring
                            (->.o input) (srcdir) (builddir))))
              (c-object
               (inputs (list input))
               (output output)
               (cppflags (c-binary-cppflags bin))
               (cflags (append (c-binary-cflags bin) cflags))
               (pic? (c-binary-shared? bin)))))
           (x x))
         (inputs-of bin)))
  (set! (output-of bin)
        (string-append (builddir) "/" (output-of bin))))

(define-method (toolchain-of (_ <c-binary>))
  (c-toolchain))

(define-configure-class <c++-binary> (<c-binary>))

(define-method (toolchain-of (_ <c++-binary>))
  (c++-toolchain))

(define-method (input-transformer (bin <c++-binary>)
                                  (input <string>)
                                  (output <string>))
  (c++-object
   (inputs (list input))
   (output output)
   (cppflags (c-binary-cppflags bin))
   (cflags (c-binary-cflags bin))
   (pic? (c-binary-shared? bin))))

(define-method (build (this <c-binary>)
                      (inputs <list>)
                      (output <string>))
  (mkdir-p (dirname output))
  (invoke
   (format #f "LINK\t~a" output)
   (if (c-binary-shared? this)
       (list (toolchain-of this)
             (c-binary-cppflags this)
             diagnostics-color
             (c-binary-cflags this)
             (c-binary-ldflags this)
             (if (c-binary-library? this)
                 (list "-shared")
                 '())
             "-o" output
             (map (lambda (input)
                    (match-glob input
                      (("*.o" "*.s" "*.S") input)
                      (("*.so")
                       (string-replace-substring
                        (basename input ".so")
                        "lib" "-l"))
                      (else
                       (raise-exception
                        (make-exception
                         (make-external-error)
                         (make-exception-with-irritants input)
                         (make-exception-with-message
                          "Unsupported input for C binary"))))))
                  inputs)
             (c-binary-libs this))
       (list (toolchain-of this)
             (c-binary-cppflags this)
             diagnostics-color
             (c-binary-cflags this)
             (c-binary-ldflags this)
             "-static"
             "-o" output
             (map (lambda (input)
                    (match-glob input
                      (("*.o" "*.s" "*.S") input)
                      (else
                       (raise-exception
                        (make-exception
                         (make-external-error)
                         (make-exception-with-irritants input)
                         (make-exception-with-message
                          "Unsupported input for C binary"))))))
                  inputs)
             (c-binary-libs this)))))

(define-method (require (this <buildable>))

  (define inputs
    (map
     output-of
     (inputs-of this)))

  (define output
    (output-of this))

  (define (build%)
    (build this inputs output))

  (when (enabled? this)
    (with-mutex (lock-of this)
      (cond
       ((any (cut eq? 'error <>) (require (inputs-of this)))
        (set! (state-of this) 'error))
       ((eq? (state-of this) 'void)
        (with-exception-handler
            (lambda (exn)
              (set! (state-of this) 'error)
              (unless (build-error? exn)
                (raise-exception exn)))
          (lambda ()
            (if (not (file-exists? output))
                (build%)
                (let ((input-timestamp
                       (apply max (map timestamp-of inputs)))
                      (output-timestamp (timestamp-of output)))
                  (when (> input-timestamp output-timestamp)
                    (build%))))
            (set! (state-of this) 'built))
          #:unwind? #t)))
      (state-of this))))

;;; We do not use (ice-9 futures) here because we would starve the workers if
;;; acquiring too many locks.
;;;
;;; This can be fixed if using guile-parallel.
(define-method (require (stuffs <list>))
  (if (parallel-build?)
      (parameterize ((parallel-build? #f))
        (map join-thread
             (map (lambda (stuff)
                    (begin-thread
                     (require stuff)))
                  stuffs)))
      (map require stuffs)))

(define-method (reset! (file <string>))
  #t)

(define-method (reset! (this <buildable>))
  (for-each reset! (inputs-of this))
  (set! (state-of this) 'void))

(define-method (reset! (stuffs <list>))
  (for-each reset! stuffs))

(define-method (require (file <string>))
  (unless (file-exists? file)
    (&missing-file! file))
  'exists)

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

;;; Install inputs file.
(define-method (install! (file <string>) (into-directory <string>))
  (if (file-exists? file)
      (let ((target (string-append into-directory "/"
                                   (basename file))))
        (mkdir-p into-directory)
        (format (current-output-port) "\tINSTALL\t~a\n" target)
        (copy-file file target))
      (&missing-file! file)))

(define-method (install! (this <buildable>))
  (and=> (and (enabled? this) (output-of this))
         (lambda (output)
           (install! output (install-location this)))))

(define-method (install! (stuffs <list>))
  (for-each (cut install! <>) stuffs))

(define-method (install! (stuffs <list>) (into-directory <string>))
  (for-each (cut install! <> into-directory) stuffs))
