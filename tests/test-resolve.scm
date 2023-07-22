(define-module (tests test-resolve)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "patch_resolve" 5)

(test-before-init patch:resolve "")

(test-assert "Resolving nothing"
  (= ffi:PATCH_NOP
     (ffi:patch-resolve %null-pointer %null-pointer
                        %null-pointer %null-pointer)))

(test-eq "Resolving scm_gc in libguile.so"
  'success
  (patch:resolve
   (const 'success)
   patch:print-errors
   "scm_gc"
   #:module "libguile*"))

(test-eq "Resolving unknown symbol in libguile.so"
  'success
  (patch:resolve
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_ERR_LOCATION)
          'success
          (patch:print-errors "resolve" (list error)))))
   "not-a-symbol-in-libguile-hopefully"
   #:module "libguile*"))

(test-eq "Resolving scm_gc in wrong module"
  'success
  (patch:resolve
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_ERR_LOCATION)
          'success
          (patch:print-errors "resolve" (list error)))))
   "scm_gc"
   #:module "*-not-a-module-hopefully"))

(test-end "patch_resolve")
