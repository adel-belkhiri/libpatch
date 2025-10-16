(define-module (project libpatch tools benchmark-utils)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 match)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (ice-9 top-repl)
  #:use-module (project libpatch tools json)
  #:use-module (project libpatch tools common)
  #:use-module (project libpatch tools invoke)
  #:use-module (rnrs bytevectors)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-37)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:export (average
            bytes->mega-bytes
            gnuplot
            launch-repl
            make-simple-option
            make-tmpfile
            options->keywords
            print-benchmark/json
            standard-deviation
            with-environment
            set-unlimited-stack)
  #:re-export (abort?
               printf
               eprintf)
  #:re-export-and-replace (system*))


(define (bytes->mega-bytes bytes)
  (/ bytes 1024 1024))



;;; Options parsing.
(define* (make-simple-option long-name
                             #:key
                             short-name
                             require-arg?
                             optional-arg?
                             (transform identity))
  (option (if short-name
              (list short-name long-name)
              (list long-name))
          require-arg?
          optional-arg?
          (lambda (option name value options . args)
            (apply values
                   (acons
                    (string->symbol long-name)
                    (transform value)
                    options)
                   args))))

(define* (options->keywords options #:optional (renames '()))
  (append-map
   (match-lambda
     ((key . value)
      (let ((key (or (assq-ref renames key) key)))
        (list (symbol->keyword key) value))))
   (delete-duplicates options (lambda (a b)
                                (equal? (car a) (car b))))))


;;; Environment.
(define-syntax-rule (with-environment ((name value) ...) expr expr* ...)
  (dynamic-wind
    (lambda () (setenv name value) ...)
    (lambda () expr expr* ...)
    (lambda () (unsetenv name) ...)))

(define (make-tmpfile)
  (mkstemp "/tmp/libpatch-benchmark-XXXXXX"))

(define (average data)
  (let loop ((data data)
             (acc 0)
             (N 0))
    (if (null? data)
        (/ acc N)
        (loop
         (cdr data)
         (+ acc (car data))
         (1+ N)))))

(define (standard-deviation data avg)
  (let loop ((data data)
             (acc 0)
             (N 0))
    (if (null? data)
        (sqrt (/ acc N))
        (loop
         (cdr data)
         (+ acc (expt (- (car data) avg) 2))
         (1+ N)))))

;;; REPL
(define (launch-repl bindings)
  (set-current-module
   (resolve-module '(guile-user)))
  (load-user-init)
  (for-each
   (match-lambda
     ((description name value)
      (format (current-output-port) "~a available in variable: `~a'\n" description name)
      (module-define! (current-module) name value)))
   bindings)
  (top-repl))

;;; Plot.
(define* (gnuplot script
                  #:key
                  (delete-file? #f))
  (unless (getenv "LC_ALL")
    (setenv
     "LC_ALL" "en_US.UTF-8"))
  (flush-all-ports)
  (system*
   "gnuplot"
   (port-filename script))
  (delete-file (port-filename script)))

;;; Formatters.
(define (print-benchmark/json path data)
  (call-with-output-file path
    (cut scm->json data <> #:pretty #t)))

(define get-pthread-default-attr
  (let ((fn (foreign-library-function #f "pthread_getattr_default_np"
                                      #:return-type int
                                      #:arg-types '(*))))
    (lambda (bv)
      (fn (bytevector->pointer bv)))))

(define set-pthread-default-attr
  (let ((fn (foreign-library-function #f "pthread_setattr_default_np"
                            #:return-type int
                            #:arg-types '(*))))
    (lambda (bv)
      (fn (bytevector->pointer bv)))))

(define set-pthread-attr-stack-size
  (let ((fn (foreign-library-function #f "pthread_attr_setstacksize"
                                      #:return-type int
                                      #:arg-types (list '* size_t))))
    (lambda (bv size)
      (fn (bytevector->pointer bv) size))))

(define (set-unlimited-stack)
  (let ((attr (make-bytevector conf:pthread_attr_t_sizeof)))
    (and
     (zero? (get-pthread-default-attr attr))
     (zero? (set-pthread-attr-stack-size attr (* 1024 1024 1024)))  ; 1 GB
     (zero? (set-pthread-default-attr attr))
     (begin
       (setrlimit 'stack #f #f)
       #t))))
