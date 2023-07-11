(define-module (tools common)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:export (setenv*
            success-value))

(define-syntax-rule (setenv* (name value) ...)
  (begin
    (setenv name value) ...))

(define (success-value status)
  (or (status:exit-val status)
      (status:term-sig status)))
