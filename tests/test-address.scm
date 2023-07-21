(define-module (tests test-address)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "patch_address" 4)

(test-before-init patch:address 0)

(test-assert "PATCH_ERR_BAD_REF"
  (patch:address
   (const #f)
   (match-lambda
     ((error)
      (= (patch:error-code error) ffi:PATCH_ERR_BAD_REF)))
   1000000))

(test-assert "PATCH_NOP"
  (= ffi:PATCH_NOP (ffi:patch-address 0 %null-pointer)))

(test-eq "Address of scm_gc"
  'success
  (patch:resolve
   (lambda (function-address function-size)
     (patch:make
      (lambda (patch)
        (patch:address
         (lambda (address)
           (let ((scm-gc (pointer-address
                          (foreign-library-pointer #f "scm_gc"))))
             (and
              (= scm-gc function-address)
              (<= scm-gc address)
              (< address (+ scm-gc function-size))
              'success)))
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

(test-end "patch_address")
