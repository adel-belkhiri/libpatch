(define-module (tests test-fini)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "patch_fini" 2)

(test-before-init patch:fini)

(test-assert "Finalization after initialization"
  (eval-in-subprocess
   (patch:init
    (lambda ()
      (patch:fini
       (const #t)
       (const #f)))
    (const #t))))

(test-end "patch_fini")
