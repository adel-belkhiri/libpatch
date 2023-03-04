;;; IMPORT ME.

(use-modules
 (ice-9 match)
 (ice-9 popen)
 (ice-9 textual-ports)
 (ice-9 top-repl)
 (srfi srfi-37))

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

(define* (make-simple-option long-name
                             #:key
                             short-name
                             require-arg?
                             optional-arg?
                             (transform identity))
  (option (if short-name
              (list short-name long-name)
              long-name)
          require-arg?
          optional-arg?
          (lambda (option name value options args)
            (values
             (acons
              (string->symbol long-name)
              (transform value)
              options)
             args))))

(define find-binary
  (let ((paths (string-split (getenv "PATH") #\:)))
    (lambda (name)
      (let/ec return
        (for-each (lambda (path)
                    (let ((try (string-append path "/" name)))
                      (when (file-exists? try)
                        (return try))))
                  paths)
        (raise-exception
         (make-exception
          (make-external-error)
          (make-exception-with-irritants name)
          (make-exception-with-message "Could not find binary in PATH")))))))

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
  (when delete-file?
    (delete-file (port-filename script))))

;;; Formatters.
(define (print-benchmark/json path data)
  (use-modules (json))
  (call-with-output-file path
    (cut scm->json data <> #:pretty #t)))
