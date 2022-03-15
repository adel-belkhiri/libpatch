(include "common.scm")

(use-modules
 (srfi srfi-26))

(define cookies '())

(define default-target
  (list (string->pointer "patch_me") patch-me/fit))

(define (add-cookie! cookie)
  (set! cookies (cons cookie cookies)))

(define* (queue% op
                 #:key
                 (target default-target)
                 (handler (list %null-pointer %null-pointer)))
  (apply queue (append (cons op target) handler)))

(test-begin "Operation scheduling")

(test-assert "Installing probe"
  (repeat 10 (add-cookie! (queue% 'install))))

(test-assert "Probe with absolute address"
  (add-cookie! (queue% 'install
                       #:target (list (libtest-addr "patch_me")))))

(test-assert "Uninstalling probe"
  (repeat 10 (add-cookie! (queue% 'uninstall))))

(test-assert "Canceling all operations"
  (for-each (cut cancel <>) cookies))

(test-patch-error "Canceling none-existing operations"
  (for-each (cut cancel <>) cookies))

(test-patch-error "Invalid operation type"
  (queue% -1))

(test-patch-error "Instruction offset too large"
  ;; Hopefully this function won't get that large.
  (queue% 'install #:target (list (string->pointer "patch_me") patch-me/out-of-bound)))

(test-patch-error "Bad function"
  (queue% 'install #:target (list (string->pointer "DOES_NOT_EXIST") 0)))

(test-patch-error "No function at address"
  (queue% 'install #:target (list 1)))

(when risc? (test-skip 1))
(test-patch-error "Address not on an instruction boundary"
  (queue% 'install #:target (list patch-me/misalign)))

(fini)

(test-end "Operation scheduling")
