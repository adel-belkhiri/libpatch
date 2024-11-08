(define-module (project configure states)
  #:use-module (ice-9 exceptions)
  #:use-module (srfi srfi-1)
  #:export (current-builddir
            current-srcdir
            current-variables
            push-error!
            with-accumulate-errors))

(define current-builddir (make-parameter #f))
(define current-srcdir (make-parameter #f))
(define current-variables (make-parameter #f))

(define current-errors (make-fluid #f))

(define (push-error! exn)
  (fluid-set!
   current-errors
   (cons exn (fluid-ref current-errors))))

(define-syntax-rule (with-accumulate-errors handler thunk)
  (with-fluids ((current-errors '()))
    (let ((value (thunk)))
      (call-with-values
          (lambda ()
            (partition warning? (fluid-ref current-errors)))
        (lambda (warnings errors)
          (call-with-values
              (lambda () (values value warnings errors))
              handler))))))
