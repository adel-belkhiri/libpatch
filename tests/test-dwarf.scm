(define-module (tests test-dwarf)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "dwarf" 1)

(test-eq "Address of scm_gc"
  'success
  (patch:init
   (lambda ()
     (let ((scm-gc (pointer-address
                    (foreign-library-pointer #f "scm_gc"))))
       (patch:make
        (const 'success)
        (lambda (errors results)
          (patch:print-errors "make" errors)
          (patch:print-results results))
        (patch:make-range-location scm-gc 0 'forward 'first)
        (patch:make-exec-model-probe (const #t))
        #:patch? #t)))
   (lambda (errors)
     (patch:print-errors "init" errors))))

(test-end "dwarf")
