(define-module (tests test-drop)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "patch_drop" 4)

(test-before-init patch:drop 0)

(test-assert "PATCH_ERR_BAD_REF"
  (patch:drop
   (const #f)
   (match-lambda
     ((error)
      (= (patch:error-code error) ffi:PATCH_ERR_BAD_REF)))
   1000000))

(test-eq "Drop disabled scm_gc"
  'success
  (patch:resolve
   (lambda (function-address function-size)
     (patch:make
      (lambda (patch)
        (patch:drop
         (const 'success)
         (lambda (errors)
           (patch:print-errors "drop" errors))
         patch))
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

(test-eq "Drop enabled scm_gc"
  'success
  (patch:resolve
   (lambda (function-address function-size)
     (patch:make
      (lambda (patch)
        (patch:enable
         (lambda ()
           (patch:commit
            (lambda ()
              (patch:drop
               (lambda ()
                 (patch:commit
                  (const 'success)
                  (lambda (errors)
                    (patch:print-errors "post-commit" errors))))
               (lambda errors
                 (patch:print-errors "drop" errors))
               patch))
            (lambda errors
              (patch:print-errors "pre-commit" errors))))
         (lambda (errors)
           (patch:print-errors "enable" errors))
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

(test-end "patch_drop")
