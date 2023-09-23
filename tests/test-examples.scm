(define-module (tests test-examples)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:use-module (tests common))

(define (run-example name)
  (let ((binary (string-append "examples/" name))
        (log (string-append "examples/" name ".log")))
    (call-with-output-file log
      (lambda (port)
        (let ((out (port->fdes port))
              (cpid (primitive-fork)))
          (cond
           ((= 0 cpid)
            (dup2 out 1)
            (dup2 out 2)
            (execlp binary binary))
           (else
            (close out)
            (emit-success-result
             (cdr (waitpid cpid))))))))))

(test-begin "examples" 2)

(test-assert "tutorial.c"
  (run-example "tutorial"))

(test-assert "divertion.c"
  (run-example "divertion"))

(test-end "examples")
