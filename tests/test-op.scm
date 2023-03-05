(use-modules
 (libpatch patch)
 (tests common)
 (srfi srfi-26))

(define cookies '())

(define (add-cookie! cookie)
  (set! cookies (cons cookie cookies)))

(define* (queue% type
                 #:key
                 (target default-target)
                 (handler null-handler))
  (apply queue (list type handler target)))

(test-begin "Operation scheduling")

(test-assert "Installing probe"
  (repeat 10 (add-cookie! (queue% 'install))))

(test-assert "Uninstalling probe"
  (repeat 10 (add-cookie! (queue% 'uninstall))))

(test-assert "Canceling all operations"
  (for-each (cut cancel <>) cookies))

(test-patch-error "Canceling none-existing operations"
  (for-each (cut cancel <>) cookies))

(test-patch-error "Invalid operation type"
  (queue% 100000))

(test-patch-error "No function at address"
  (queue% 'install #:target 0))

(unless (eq? arch 'x86_64) (test-skip "x86-64"))
(test-group "x86-64"

  (test-assert "Patch with instruction offset."
    (queue% 'install #:target (list "patch_me" 53)))

  (test-patch-error "Patch with instruction offset too far."
    (queue% 'install #:target (list "patch_me" #xffffffff)))

  (test-patch-error "Address not on an instruction boundary"
    (queue% 'install #:target (+ 2 (libtest-addr "patch_me")))))

(test-end "Operation scheduling")

(fini)
