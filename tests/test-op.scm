(include "common.scm")

(use-modules
 (srfi srfi-26))

(define cookies '())

(define (add-cookie! cookie)
  (set! cookies (cons cookie cookies)))

(define* (queue% type
                 #:key
                 (target default-target)
                 (handler %null-pointer))
  (apply queue (list type handler target)))

(test-begin "Operation scheduling")

(test-assert "Installing probe"
  (repeat 10 (add-cookie! (queue% 'install))))

(test-assert "Probe with absolute address"
  (add-cookie! (queue% 'install
                       #:target (list (libtest-addr "patch_me")))))

(test-assert "Probe with function instruction offset"
  (add-cookie! (queue% 'install
                       #:target (list "patch_me" 0))))
(test-assert "Uninstalling probe"
  (repeat 10 (add-cookie! (queue% 'uninstall))))

(test-assert "Canceling all operations"
  (for-each (cut cancel <>) cookies))

(test-patch-error "Canceling none-existing operations"
  (for-each (cut cancel <>) cookies))

(test-patch-error "Invalid operation type"
  (queue% 100000))

(test-patch-error "Bad function"
  (queue% 'install #:target (list "DOES_NOT_EXIST" 0)))

(test-patch-error "No function at address"
  (queue% 'install #:target (list 1)))

(unless (eq? arch 'x86_64) (test-skip "x86-64"))
(test-group "x86-64"
  (test-patch-error "Instruction offset too large"
    (queue% 'install #:target (list "patch_me" 100000000000000)))

  (test-patch-error "Address not on an instruction boundary"
    (queue% 'install #:target (list (+ 2 (libtest-addr "patch_me"))))))

(test-end "Operation scheduling")

(fini)
