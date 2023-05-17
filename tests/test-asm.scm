(define-module (tests test-asm)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(define libtest
  (load-foreign-library "libtest"))

(define patch-me
  (foreign-library-function libtest "patch_me"))

(define patch-me-leaf
  (foreign-library-function libtest "patch_me_leaf"))

(define *the-counter* 0)

(define (read-counter)
  *the-counter*)

(define dummy-probe
  (patch:make-exec-model-probe
   (lambda _
     (set! *the-counter* (1+ *the-counter*)))))

(define dummy-probe-return
  (patch:make-exec-model-probe-return
   (lambda _
     (set! *the-counter* (1+ *the-counter*)))))

(define* (test-patch-me symbol expected-hit
                        #:optional
                        (variant patch-me)
                        (exec-model dummy-probe))
  (test-eq symbol
    'success
    (patch:make
     (lambda (patch)
       (patch:enable
        (lambda ()
          (patch:commit
           (lambda ()
             (let ((counter (read-counter)))
               (variant)
               (let ((hit (- (read-counter) counter)))
                 (patch:drop
                  (lambda ()
                    (patch:commit
                     (lambda ()
                       (when (= hit expected-hit)
                         'success))
                     (lambda (errors)
                       (patch:print-errors "post-commit" errors))))
                  (lambda (errors)
                    (patch:print-errors "drop" errors))
                  patch))))
           (lambda (errors)
             (patch:print-errors "pre-commit" errors))))
        (lambda (errors)
          (patch:print-errors "enable" errors))
        patch))
     (lambda (errors results)
       (patch:print-errors "make" errors)
       (patch:print-results results))
     (patch:make-address-location
      (pointer-address (foreign-library-pointer libtest symbol)))
     exec-model)))

(test-begin "asm" 14)

(patch:init
 (const #t)
 (lambda (errors)
   (patch:print-errors "init" errors)
   (exit #f)))

(unless (eq? arch 'x86_64)
  (test-skip "x86_64"))
(test-begin "x86_64" 14)

(define x86-symbols
  '("patch_me_relative_call"
    "patch_me_relative_jump"
    "patch_me_relative_jump_cond"
    "patch_me_relative_mov"
    "patch_me_redundant_mov"
    "patch_me_relative_push"
    "patch_me_relative_cmp"))

(test-eq "Can not patch endbr64"
  'success
  (patch:resolve
   (lambda (function-address function-size)
     (patch:make
      (const #f)
      (match-lambda*
        (((error) results)
         (if (= (patch:error-code error) ffi:PATCH_ERR_FAIL)
             'success
             (begin
               (patch:print-errors "make" (list errors))
               (patch:print-results results)))))
      (patch:make-address-location function-address)
      dummy-probe))
   (lambda (errors)
     (patch:print-errors "resolve" errors))
   "patch_me"
   #:module "libtest.so"))

(for-each (cut test-patch-me <> 1) x86-symbols)

(for-each
 (cut test-patch-me <> #x10)
 '("patch_me_loopne"
   "patch_me_loope"
   "patch_me_loop"
   "patch_me_jrcxz"))

(test-patch-me "patch_me_leaf_jump" 2 patch-me-leaf dummy-probe-return)

(test-eq "All together"
  'success
  (begin
    (patch:drop-all
     (lambda ()
       (patch:commit
        (const #t)
        (const #t)))
     (const #t))
    (for-each
     (lambda (symbol)
       (patch:make
        (const #t)
        (lambda (errors results)
          (patch:print-errors "make" errors)
          (patch:print-results results))
        (patch:make-address-location
         (pointer-address (foreign-library-pointer libtest symbol)))
        dummy-probe))
     x86-symbols)
    (patch:enable-all
     (lambda ()
       (patch:commit
        (lambda ()
          (let ((counter (read-counter)))
            (patch-me)
            (let ((hit (- (read-counter) counter)))
              (when (= hit (length x86-symbols))
                'success))))
        (lambda (errors)
          (patch:print-errors "commit" errors))))
     (lambda (errors)
       (patch:print-errors "enable-all" errors)))))

(test-end "x86_64")

(test-end "asm")
