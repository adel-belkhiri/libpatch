(define-module (project libpatch build tests)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 match)
  #:use-module (project build)
  #:use-module (project build c)
  #:use-module (project build test-suite guile)
  #:use-module (project libpatch build libraries)
  #:use-module (project utils list)
  #:export (all-tests
            libtest
            native-tests))

(define libtest
  (c-binary
   (inputs
    (list (string-append "tests/libtest/" conf:arch "/program.S")))
   (library? #t)
   (output "tests/libtest.so")))

(define native-test-sources
  (let ((maybe-sanitize-thread
         (if conf:tsan-native-benchmarks
             '("-fsanitize=thread")
             '())))
    (cond-list `(("stress.c" ,maybe-sanitize-thread)
                 ("stress-gc.c" ,maybe-sanitize-thread)
                 ("tail-call.c" ())
                 ("float.c" ()))
      ((string=? conf:arch "x86_64")
       '("x86-64/around-indirect-register-jump.c" ("-fno-sanitize=all"))
       '("x86-64/around-indirect-memory-jump.c" ("-fno-sanitize=all"))
       '("x86-64/around-indirect-register-call.c" ("-fno-sanitize=all"))
       '("x86-64/around-indirect-memory-call.c" ("-fno-sanitize=all"))
       '("x86-64/around-ret.c" ("-fno-sanitize=all"))
       '("x86-64/shared-nop-slots.c" ())
       '("x86-64/executed-padding.c" ())
       '("x86-64/demand-pool.c" ("-fPIE") "-pie")
       '("x86-64/olx-origin.c" ())
       '("x86-64/gpr.c" ("-mgeneral-regs-only" "-fno-sanitize=all"))
       '("x86-64/validate-stack-pointer.c" ())
       '("x86-64/push-rip.c" ())))))

(define native-tests
  (map
   (match-lambda
     ((source extra-cflags . extra-ldflags)
      (c-binary
       (enabled? #t)
       (inputs
        (list (string-append "tests/natives/" source)
              libpatch))
       (cflags
        (append
         (list "-O3 -ggdb3")
         extra-cflags))
       (ldflags (append (list "-Llib" "-rdynamic") extra-ldflags))
       (libs (list "-pthread"))
       (output
        (string-append "tests/natives/" (basename source ".c"))))))
   native-test-sources))

(define-syntax-rule (libpatch-test-suite fields ...)
  (guile-test-suite
   fields ...
   (inputs (list libpatch))))

(define-public test-address
  (libpatch-test-suite
   (script "tests/test-address.scm")))

(define-public test-asm
  (libpatch-test-suite
   (inputs (list libtest libpatch))
   (script "tests/test-asm.scm")))

(define-public test-canon
  (libpatch-test-suite
   (script "tests/test-canon.scm")))

(define-public test-compile-header
  (libpatch-test-suite
   (script "tests/test-compile-header.scm")))

(define-public test-configure
  (libpatch-test-suite
   (script "tests/test-configure.scm")))

(define-public test-disable
  (libpatch-test-suite
   (script "tests/test-disable.scm")))

(define-public test-disable-all
  (libpatch-test-suite
   (script "tests/test-disable-all.scm")))

(define-public test-drop
  (libpatch-test-suite
   (script "tests/test-drop.scm")))

(define-public test-drop-all
  (libpatch-test-suite
   (script "tests/test-drop-all.scm")))

(define-public test-dwarf
  (libpatch-test-suite
   (script "tests/test-dwarf.scm")))

(define-public test-enable
  (libpatch-test-suite
   (script "tests/test-enable.scm")))

(define-public test-enable-all
  (libpatch-test-suite
   (script "tests/test-enable-all.scm")))

(define-public test-examples
  (libpatch-test-suite
   (script "tests/test-examples.scm")))

(define-public test-fini
  (libpatch-test-suite
   (script "tests/test-fini.scm")))

(define-public test-ftrace
  (libpatch-test-suite
   (script "tests/test-ftrace.scm")))

(define-public test-init
  (libpatch-test-suite
   (script "tests/test-init.scm")))

(define-public test-integrity
  (libpatch-test-suite
   (script "tests/test-integrity.scm")))

(define-public test-linkage
  (libpatch-test-suite
   (script "tests/test-linkage.scm")))

(define-public test-manpages
  (libpatch-test-suite
   (script "tests/test-manpages.scm")))

(define-public test-misc
  (libpatch-test-suite
   (script "tests/test-misc.scm")))

(define-public test-natives
  (libpatch-test-suite
   (script "tests/test-natives.scm")))

(define-public test-resolve
  (libpatch-test-suite
   (script "tests/test-resolve.scm")))

(define-public test-states
  (libpatch-test-suite
   (script "tests/test-states.scm")))

(define-public test-unwind
  (libpatch-test-suite
   (script "tests/test-unwind.scm")))

(define (all-tests)
  (list test-address
        test-asm
        test-canon
        test-compile-header
        test-configure
        test-disable
        test-disable-all
        test-drop
        test-drop-all
        test-dwarf
        test-enable
        test-enable-all
        test-examples
        test-fini
        test-ftrace
        test-init
        test-integrity
        test-linkage
        test-manpages
        test-misc
        test-natives
        test-resolve
        test-states
        test-unwind))
