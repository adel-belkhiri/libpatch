(include "common.scm")

(use-modules
 (srfi srfi-26))

(define cookies '())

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

(test-patch-error "Bad function"
  (queue% 'install #:target (list (string->pointer "DOES_NOT_EXIST") 0)))

(test-patch-error "No function at address"
  (queue% 'install #:target (list 1)))

(unless (eq? arch 'x86_64) (test-skip "x86-64"))
(test-group "x86-64"
  (test-patch-error "Instruction offset too large"
    (queue% 'install #:target (list (string->pointer "patch_me")
                                    x86-64/out-of-bound)))

  (test-patch-error "Address not on an instruction boundary"
    (queue% 'install #:target (list x86-64/misalign))))

(test-end "Operation scheduling")

(fini)
