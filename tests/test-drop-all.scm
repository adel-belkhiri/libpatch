(define-module (tests test-drop-all)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "patch_drop_all" 4)

(test-before-init patch:drop-all)

(test-eq  "Drop-all no patches"
  'success
  (patch:drop-all
   (const 'success)
   (const #f)))

(test-eq "Drop-all one patch"
  'success
  (patch:resolve
   (lambda (function-address function-size)
     (patch:make
      (lambda (patch)
        (patch:drop-all
         (lambda ()
           (patch:drop
            (const #f)
            (const 'success)
            patch))
         (const #f)))
      (lambda (errors results)
        (patch:print-errors "make" results)
        (patch:print-results results))
      (patch:make-range-location function-address
                                 (+ function-address function-size)
                                 'forward 'first)
      (patch:make-exec-model-probe (const #t))
      #:patch? #t))
   (lambda (errors)
     (patch:print-errors "resolve" errors)
     #f)
   "scm_gc"
   #:module "libguile*"))

(test-eq "Drop-all two patches"
  'success
  (patch:resolve
   (lambda (function-address function-size)
     (patch:make
      (lambda (patch-1)
        (patch:make
         (lambda (patch-2)
           (patch:drop-all
            (lambda ()
              (patch:drop
               (const #f)
               (match-lambda
                 ((error)
                  (if (= (patch:error-code error) ffi:PATCH_ERR_BAD_REF)
                      (patch:drop
                       (const #f)
                       (match-lambda
                         ((error)
                          (if (= (patch:error-code error) ffi:PATCH_ERR_BAD_REF)
                              'success
                              (patch:print-errors "drop" (list error)))))
                       patch-2)
                      (patch:print-errors "drop" (list error)))))
               patch-1))
            (const #f)))
         (lambda (errors results)
           (patch:print-errors "make" results)
           (patch:print-results results))
         (patch:make-range-location function-address
                                    (+ function-address function-size)
                                    'forward 'first)
         (patch:make-exec-model-probe (const #t))
         #:patch? #t))
      (lambda (errors results)
        (patch:print-errors "make" results)
        (patch:print-results results))
      (patch:make-range-location function-address
                                 (+ function-address function-size)
                                 'forward 'first)
      (patch:make-exec-model-probe (const #t))
      #:patch? #t))
   (lambda (errors)
     (patch:print-errors "resolve" errors)
     #f)
   "scm_gc"
   #:module "libguile*"))

(test-end "patch_drop_all")
