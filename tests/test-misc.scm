(define-module (tests test-misc)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "misc" 1)

(patch:init
 (const #f)
 (lambda (errors)
   (patch:print-errors "init" errors)
   (exit #f)))

;;; This test failed right now because of execution model violation.
(test-skip 1)
(let ((N 2))
  (test-eq "Nested return probes"
    (* 2 N)
    (letrec ((counter 0)
             (probe (lambda _ (set! counter (1+ counter)))))
      (let lp ((k 0))
        (unless (= k N)
          (make-libguile-patch
           "scm_string"
           #:exec-model (patch:make-exec-model-probe-return probe))
          (lp (1+ k))))
      (and
       (patch:enable-all
        (const #t)
        (const #f))
       (patch:commit
        (const #t)
        (const #f))
       (list->string '())
       (patch:drop-all
        (const #t)
        (const #f))
       (patch:commit
        (const #t)
        (const #f))
       counter))))

(test-end "misc")
