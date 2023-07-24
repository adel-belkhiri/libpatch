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

(test-begin "natives" 4)

(test-assert "float"
  (run-native-test "float"))

(test-assert "tail-call"
  (run-native-test "tail-call"))

(test-assert "stress"
  (run-native-test "stress"))

(test-assert "stress-gc"
  (run-native-test "stress-gc"))

(test-end "natives")
