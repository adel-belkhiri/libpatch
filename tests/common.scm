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


(init 4)
