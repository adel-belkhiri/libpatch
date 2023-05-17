(define-module (tests test-unwind)
  #:use-module (ice-9 match)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:)
  #:use-module (srfi srfi-64)
  #:use-module (tests common))

(test-begin "patch_unwind" 2)

(test-before-init patch:unwind 0)

(test-eq "PATCH_ERR_INVAL"
  'success
  (patch:unwind
   (const #f)
   (match-lambda
     ((error)
      (and (= (patch:error-code error) ffi:PATCH_ERR_INVAL)
           'success)))
   1))

(test-end "patch_unwind")
