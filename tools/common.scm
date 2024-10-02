(define-module (tools common)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 control)
  #:use-module (ice-9 match)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:export (abort?
            cond-list
            current-computation
            setenv*
            printf
            eprintf
            with-abort-on-sigint))


;;; Syntaxes.
(define-syntax printf
  (syntax-rules ()
    ((_ msg)
     (display msg))
    ((_ fmt args ...)
     (format (current-output-port) fmt args ...))))

(define-syntax eprintf
  (syntax-rules ()
    ((_ msg)
     (display msg (current-error-port)))
    ((_ fmt args ...)
     (format (current-error-port) fmt args ...))))

(define-syntax-rule (cond-list base-list (condition extra-elements ...) ...)
  (append
   base-list
   (if condition
       (list extra-elements ...)
       '()) ...))

(define-syntax-rule (setenv* (name value) ...)
  (begin
    (setenv name value) ...))

(define current-computation
  (make-parameter "computation"))

(define* (abort? #:optional (prompt (current-computation)))
  (printf "\rCtrl-C pressed.  Abort ~a? [y/N] " prompt)
  (match (string-downcase (get-line (current-input-port)))
    ((or "y" "ye" "yes" "Y" "YE" "YES")
     #t)
    ((or "n" "no" "N" "NO" "")
     #f)
    (something
     (printf "Invalid answers.\n")
     (abort? prompt))))

(define +abort+ '(abort))

(define (with-abort-on-sigint thunk)
  (match (sigaction SIGINT)
    ((handler . flags)
     (let ((value
            (let/ec return
              (dynamic-wind
                (lambda ()
                  (sigaction SIGINT
                    (lambda _
                      (when (abort?)
                        (return +abort+)))))
                thunk
                (lambda ()
                  (sigaction SIGINT handler flags))))))
       (when (eq? +abort+ value)
         (raise SIGINT))
       value))))
