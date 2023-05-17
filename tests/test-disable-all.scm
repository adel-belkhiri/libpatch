(define-module (tests test-disable-all)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 match)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:)
  #:use-module (srfi srfi-64)
  #:use-module (tests common))

(test-begin "patch_enable_all" 2)

(test-before-init patch:enable 0)

(define patch/scm-car
  (make-libguile-patch "scm_car"))

(define patch/scm-cdr
  (make-libguile-patch "scm_cdr"))

(test-eq "Disabled multiple patches"
  'success
  (and
   (patch:enable-all
    (const #t)
    (const #f))
   (ensure-patch-states patch/scm-car
                        ffi:PATCH_DISABLED
                        ffi:PATCH_ENABLED
                        ffi:PATCH_DISABLED)
   (ensure-patch-states patch/scm-cdr
                        ffi:PATCH_DISABLED
                        ffi:PATCH_ENABLED
                        ffi:PATCH_DISABLED)
   (patch:disable-all
    (lambda ()
      (ensure-patch-states patch/scm-car
                           ffi:PATCH_DISABLED
                           ffi:PATCH_DISABLED
                           ffi:PATCH_DISABLED)
      (ensure-patch-states patch/scm-cdr
                           ffi:PATCH_DISABLED
                           ffi:PATCH_DISABLED
                           ffi:PATCH_DISABLED)
      'success)
    (const #f))))

(test-end "patch_enable_all")
