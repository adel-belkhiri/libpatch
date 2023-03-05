(define-module (tests common)
  #:use-module (ice-9 exceptions)
  #:use-module (libpatch module)
  #:use-module (libpatch patch)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:declarative? #f
  #:export (arch
            config
            const-config
            default-target
            libtest
            libtest-addr
            malloc
            null-handler
            on-panic
            patch-me
            patch-me-leaf
            repeat
            risc?
            shuffle
            test-patch-error))

(define-syntax-rule (repeat N expr expr* ...)
  (let lp ((n N) (lst '()))
    (if (= n 0)
        lst
        (lp (1- n)
            (cons
             (begin expr expr* ...) lst)))))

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

;;; Emulate userspace program.
(define libtest
  (load-module "libtest"))

(define (libtest-addr label)
  (pointer-address
   (foreign-library-pointer libtest label)))

(define patch-me
  (module-function libtest "patch_me"
                   #:arg-types (list int)))

(define patch-me-leaf
  (module-function libtest "patch_me_leaf"
                   #:arg-types (list int)))

(define default-target
  (case arch
    ((x86_64) (libtest-addr "patch_me_fit"))
    (else #f)))

(define null-handler
  (procedure->pointer void (const #t) (list '*)))

(define (shuffle lst)
  (let lp ((lst lst)
           (shuffled '())
           (N (length lst)))
    (if (<= N 1)
        (append shuffled lst)
        (let ((k (random N)))
          (lp (append (list-head lst k)
                      (list-tail lst (1+ k)))
              (cons (list-ref lst k)
                    shuffled)
              (1- N))))))

(define (on-panic file linum func)
  (format (current-error-port)
          "libpatch has panicked at [~a:~a] in ~s()\n"
          (pointer->string file)
          linum
          (pointer->string func))
  (exit EXIT_FAILURE))

(define const-config
  `((panic-hook . ,(list void on-panic (list '* int '*)))
    (debuginfo . "")
    (filter-module . "libtest.so")))

(define config
  (append
   const-config
   (or
    (and=> (getenv "TEST_CONFIG") load)
    '((hashmap-size . 2)
      (sigill . #t)
      (debuginfo . ".")
      (w^x . #f)))))

(init config)
