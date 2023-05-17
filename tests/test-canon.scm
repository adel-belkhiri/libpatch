(define-module (tests test-canon)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "patch_canon" 4)

(test-before-init patch:canon 0)

(test-assert "PATCH_ERR_BAD_REF"
  (patch:canon
   (const #f)
   (match-lambda
     ((error)
      (= (patch:error-code error) ffi:PATCH_ERR_BAD_REF)))
   1000000))

(test-assert "PATCH_NOP"
  (= ffi:PATCH_NOP (ffi:patch-canon 0 %null-pointer)))

(test-eq "Canonicalization of scm_gc"
  'success
  (patch:resolve
   (lambda (function-address function-size)
     (patch:make
      (lambda (patch)
        (patch:canon
         (lambda (module function instruction-offset)
           (and (string=? function "scm_gc")
                'success))
         (lambda (errors)
           (patch:print-errors "canon" errors))
         patch))
      (lambda (errors results)
        (patch:print-errors "make" errors)
        (patch:print-results results))
      (patch:make-range-location function-address
                                 (+ function-address function-size)
                                 'forward 'first)
      (patch:make-exec-model-probe (const #t))
      #:patch? #t))
   (lambda (errors)
     (patch:print-errors "resolve" errors))
   "scm_gc"
   #:module "libguile*"))

(test-end "patch_canon")
