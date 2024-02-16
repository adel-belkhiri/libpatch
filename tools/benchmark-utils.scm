(define-module (tools benchmark-utils)
  #:use-module (ice-9 match)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (ice-9 top-repl)
  #:use-module (json)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-37)
  #:export (abort?
            average
            bytes->mega-bytes
            eprintf
            gnuplot
            launch-repl
            make-simple-option
            make-tmpfile
            options->keywords
            print-benchmark/json
            printf
            standard-deviation
            with-environment))


;;; Syntaxes.
(define-syntax printf
  (syntax-rules ()
    ((_ msg)
     (display msg))
    ((_ fmt args ...)
     (format (current-output-port) fmt args ...))))

(define-syntax eprintf
  (syntax-rules ()
    ((_ msg)
     (display msg (current-error-port)))
    ((_ fmt args ...)
     (format (current-error-port) fmt args ...))))


;;; Helpers.
(define (abort?)
  (printf "Ctrl-C pressed.  Abort benchmark? [y/N] ")
  (match (string-downcase (get-line (current-input-port)))
    ((or "y" "yes")
     #t)
    ((or "n" "no")
     #f)
    (something
     (printf "Invalid answers.\n")
     (abort?))))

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
