(define-module (tools common)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:export (cond-list
            setenv*
            success-value))

(define-syntax-rule (cond-list base-list (condition extra-elements ...) ...)
  (append
   base-list
   (if condition
       (list extra-elements ...)
       '()) ...))

(define-syntax-rule (setenv* (name value) ...)
  (begin
    (setenv name value) ...))

(define (success-value status)
  (or (status:exit-val status)
      (status:term-sig status)))
