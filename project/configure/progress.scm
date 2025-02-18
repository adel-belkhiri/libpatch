(define-module (project configure progress)
  #:use-module (ice-9 format)
  #:export (progress
            with-nest-progress))

;;; Commentary:
;;;
;;; Simple progress report of the configuration driver.
;;;
;;; The two main primitives are:
;;;
;;;  - progress
;;;  - with-nest-progress
;;;
;;; `progress' will print a formatted string to the current output port, but
;;; will add a prefix padding proportional to the nesting level.
;;;
;;; `with-nest-progress' works similary to `progress', but increase the nesting
;;; level for the body under it.
;;;
;;; Code:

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
