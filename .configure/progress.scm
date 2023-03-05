(define-module (.configure progress)
  #:use-module (ice-9 format)
  #:export (progress
            with-nest-progress))

(define nest-level (make-parameter 0))

(define (next-nest)
  (+ 4 (nest-level)))

(define (display-nest-padding)
  (display (make-string (nest-level) #\space)
           (current-output-port)))

(define-syntax with-nest-progress
  (syntax-rules ()
    ((_ (fmt args ...) body ...)
     (begin
       (display-nest-padding)
       (format (current-output-port) fmt args ...)
       (newline (current-output-port))
       (parameterize ((nest-level (next-nest)))
         body ...)))
    ((_ simple-fmt body ...)
     (begin
       (display-nest-padding)
       (display simple-fmt (current-output-port))
       (newline (current-output-port))
       (parameterize ((nest-level (next-nest)))
         body ...)))))

(define-syntax progress
  (syntax-rules ()
    ((_ msg)
     (begin
       (display-nest-padding)
       (display msg (current-output-port))
       (newline (current-output-port))))
    ((_ fmt args ...)
     (begin
       (display-nest-padding)
       (format (current-output-port) fmt args ...)
       (newline (current-output-port))))))
