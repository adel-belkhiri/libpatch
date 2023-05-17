(define-module (tests test-disable)
  #:use-module (ice-9 match)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:)
  #:use-module (srfi srfi-64)
  #:use-module (tests common))

(test-begin "patch_disable" 2)

(test-before-init patch:disable 0)

(test-eq "Disabling bad reference"
  'success
  (patch:disable
   (const #f)
   (match-lambda
     ((error)
      (and (= (patch:error-code error) ffi:PATCH_ERR_BAD_REF)
           'success)))
   0))

(test-end "patch_disable")
