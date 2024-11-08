(define-module (project build simple)
  #:use-module (oop goops)
  #:use-module (project oop)
  #:use-module (project build)
  #:use-module (project file-system)
  #:export (<simple-buildable>
            simple-buildable))

;;;
;;; A <simple-buildable> will invoke the following form:
;;;
;;;	INPUTS OUTPUT
;;;
;;; Thus, the first input must be an executable or a script.
(define-project-class <simple-buildable> (<buildable>))

(define-method (build (this <simple-buildable>))
  (next-method)
  (let ((inputs (inputs-of this))
        (output (output-of this)))
    (invoke (format #f "GEN\t~a" output)
            (append inputs (list output)))))
