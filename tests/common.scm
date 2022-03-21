(use-modules
 (ice-9 exceptions)
 (libpatch module)
 (libpatch patch)
 ((libpatch ffi) #:prefix ffi:)
 (system foreign)
 (system foreign-library)
 (srfi srfi-1)
 (srfi srfi-26)
 (srfi srfi-64))

(define-syntax-rule (repeat N expr expr* ...)
  (let lp ([n 0])
    (when (< n N)
      (begin expr expr* ...)
      (lp (1+ n)))))

(define-syntax-rule (test-patch-error label exp exp* ...)
  (test-assert label
    (guard (exn ((patch-exception? exn) #t)
                (else (raise-exception exn)))
      exp exp* ...
      #f)))

(define arch
  (string->symbol (utsname:machine (uname))))

(define malloc
  (module-function #f "scm_malloc"
                   #:return-type '*
                   #:arg-types (list size_t)))
(define risc?
  (case arch
    ([arm64] #t)
    (else #f)))

(define support-trampoline/generic?
  (case arch
    ((x86_64) #t)
    (else #f)))

(define trampoline-size/generic
  (trampoline-size/generic))

;;; Emulate userspace program.
(define libtest
  (load-module "libtest"))

(define (libtest-addr label)
  (pointer-address
   (foreign-library-pointer libtest label)))

(define patch-me
  (module-function libtest "patch_me"
                   #:arg-types (list int)))

(define x86-64/fit 6)
(define x86-64/fit-relative-call 8)
(define x86-64/fit-relative-jump 9)
(define x86-64/fit-relative-jump-cond 12)
(define x86-64/fit-relative-mov 15)
(define x86-64/fit-relative-push 24)
(define x86-64/fit-relative-cmp 34)
(define x86-64/too-small 42)
(define x86-64/out-of-bound 43)
(define x86-64/misalign (+ (libtest-addr "patch_me") 2))

(define default-target
  (list (string->pointer "patch_me")
        (case arch
          ((x86_64) x86-64/fit)
          (else #f))))

(define valid-targets
  (let ((fn (string->pointer "patch_me")))
    (map (cut list fn <>)
         (case arch
           ((x86_64) (list
                      x86-64/fit-relative-jump-cond
                      x86-64/fit
                      x86-64/fit-relative-jump
                      x86-64/fit-relative-call

                      ;; TODO - Right now when patching relative jump cond,
                      ;; we introduce int3 for padding.  This results in
                      ;; changing the offset of fit-relative-mov.  The good
                      ;; ways would be to capture the absolute address when
                      ;; queuing and reusing it after for unpatching.
                                        ;x86-64/fit-relative-mov
                      ))
           (else #f)))))
(define secondary-target
  (list (string->pointer "patch_me")
        (case arch
          ((x86_64) x86-64/fit)
          (else #f))))

(init (list
       (list ffi:PATCH_OPT_HASHMAP_POW2_SIZE 0)))
