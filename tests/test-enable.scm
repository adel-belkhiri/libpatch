(define-module (tests test-enable)
  #:use-module (ice-9 match)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:)
  #:use-module (srfi srfi-64)
  #:use-module (tests common))

(test-begin "patch_enable" 2)

(test-before-init patch:enable 0)

(test-eq "Enabling bad reference"
  'success
  (patch:enable
   (const #f)
   (match-lambda
     ((error)
      (and (= (patch:error-code error) ffi:PATCH_ERR_BAD_REF)
           'success)))
   0))

(test-end "patch_enable")
