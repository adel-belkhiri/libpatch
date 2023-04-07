(define-module (.configure utils)
  #:use-module (.configure fs-search)
  #:use-module (srfi srfi-1)
  #:use-module (ice-9 binary-ports)
  #:use-module (ice-9 ftw)
  #:use-module (ice-9 match)
  #:use-module (ice-9 popen)
  #:export (mkdir-p
            popen
            the-null-port))

(define not-separator
  (char-set-complement
   (case (system-file-name-convention)
     ((posix) (char-set #\/))
     ((windows) (char-set #\/ #\\)))))

(define (mkdir-p dir)
  (canonicalize-path
   (let loop ((components (string-tokenize dir not-separator))
              (root (if (absolute-file-name? dir) "" ".")))
     (match components
       (() root)
       (("." . rest)
        (loop rest root))
       ((head . tail)
        (let ((new-root (string-append root "/" head)))
          (with-exception-handler
              (lambda (exn)
                (unless (and (eq? (exception-kind exn) 'system-error)
                             (= EEXIST (car (list-ref
                                             (exception-args exn) 3))))
                  (raise-exception exn)))
            (lambda () (mkdir new-root))
            #:unwind? #t)
          (loop
           tail
           new-root)))))))

(define the-null-port
  (open-file "/dev/null" "w"))

(define* (popen program arguments
                #:key
                (input #f)
                (output (current-output-port))
                (error (current-error-port)))
  (parameterize ((current-output-port output)
                 (current-error-port error))
    (let ((pipe (apply open-pipe* OPEN_WRITE program arguments)))
      (when input
        (let loop ()
          (let ((bytes (get-bytevector-some input)))
            (unless (eof-object? bytes)
              (put-bytevector pipe bytes)
              (loop)))))
      (close-pipe pipe))))
