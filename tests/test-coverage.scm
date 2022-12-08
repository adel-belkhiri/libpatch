(define-module (tests test-coverage)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (srfi srfi-64))

(define-syntax-rule (with-environment ((name value) ...) expr expr* ...)
  (dynamic-wind
    (lambda () (setenv name value) ...)
    (lambda () expr expr* ...)
    (lambda () (unsetenv name) ...)))

(define* (coverage name #:key
                   (debuginfo (string-append name ".debug"))
                   (command name))
  #f)

(test-group "coverage"
  (test-assert #t))
