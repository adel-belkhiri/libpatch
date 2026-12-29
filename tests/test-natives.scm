(define-module (tests test-natives)
  #:use-module (ice-9 ftw)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:use-module (tests common))

(define (run-native-test name)
  (let ((binary (string-append "tests/natives/" name))
        (log (string-append "tests/natives/" name ".log")))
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

(define-syntax-rule (test-native name)
  (test-assert name
    (run-native-test name)))

(test-begin "natives" 14)

(test-native "float")

(test-native "around-indirect-register-jump")

(test-native "around-indirect-register-call")

(test-native "around-indirect-memory-jump")

(test-native "around-indirect-memory-call")

(test-native "around-ret")

(test-native "shared-nop-slots")

(test-native "executed-padding")

(test-native "demand-pool")

(test-native "olx-origin")

(test-native "gpr")

(test-native "tail-call")

(test-native "stress")

(test-native "stress-gc")

(test-end "natives")
