(define-module (project configure states)
  #:use-module (ice-9 exceptions)
  #:use-module (srfi srfi-1)
  #:export (current-srcdir
            push-error!
            with-accumulate-errors))

;;; Commentary:
;;;
;;; Configuration states.
;;;
;;; These states are not meant to be used by users.  Instead, they are used by
;;; the configuration drivers.
;;;
;;; Code:

;;; Current source directory.
;;;
;;; The source direction is used to determine where inputs originated from.
;;; Typically, all input paths that are not absolute will have this path as a
;;; prefix added to them.
;;;
;;; There is no `current-builddir' because the configuration assumes that the
;;; build directory is the current working directory.
(define current-srcdir (make-parameter #f))

;;; Current pushed errors during configuration.
;;;
;;; The configuration process will go as much as it can.  For this, exceptions
;;; can be pushed using `push-error!'.  This is a fluid and not a parameter
;;; because it is mutated whenever an error is pushed.
;;;
;;; Errors are then consumed once.  This is done by `with-accumulate-errors'.
(define current-errors (make-fluid #f))

;;; Push EXCEPTION.  If no accumalator is set, raise the exception.
(define (push-error! exception)
  (if (fluid-ref current-errors)
      (fluid-set!
       current-errors
       (cons exception (fluid-ref current-errors)))
      (raise-exception exception)))

;;; Call THUNK by accumulating errors pushed with `push-error!'.  Then call
;;; HANDLER with three arguments:
;;;
;;;   The first argument is the returned value of THUNK.
;;;
;;;   The second argument is the list of warnings, i.e. pushed errors that
;;;   inherit &warning.
;;;
;;;   The third argument is the list of errors that are not warning.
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
