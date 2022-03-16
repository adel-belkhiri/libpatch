(use-modules
 (ice-9 exceptions)
 (libpatch module)
 (libpatch patch)
 (system foreign)
 (system foreign-library)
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

(define patch-me/fit
  (case arch
    ((x86_64) 6)
    (else #f)))

(define patch-me/fit-relative
  (case arch
    ((x86_64) 8)
    (else #f)))

(define patch-me/too-small
  (case arch
     ((x86_64) 11)
     (else #f)))

(define patch-me/out-of-bound
  (case arch
    ((x86_64) 12)
    (else #f)))

(define patch-me/misalign
  (false-if-exception
   (+ (libtest-addr "patch_me")
      (case arch
        ((x86_64) 2)
        (else (throw 'no-misalign))))))

(init 4)
