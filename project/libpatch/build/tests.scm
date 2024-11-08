(define-module (project libpatch build tests)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 match)
  #:use-module (project build)
  #:use-module (project build c)
  #:use-module (project build test-suite guile)
  #:use-module (project libpatch build libraries)
  #:export (all-tests
            libtest
            native-tests))

(define libtest
  (c-binary
   (inputs
    (list (string-append "tests/libtest/" conf:arch "/program.S")))
   (library? #t)
   (output "tests/libtest.so")))

(define native-tests
  (let ((maybe-sanitize-thread
         (if conf:tsan-native-benchmarks
             '("-fsanitize=thread")
             '())))
    (map
     (match-lambda
       ((source extra-cflags)
        (c-binary
         (enabled? #t)
         (inputs
          (list (string-append "tests/natives/" source)
                libpatch))
         (cflags
          (append
           (list "-O3 -ggdb3")
           extra-cflags))
         (ldflags (list "-Llib" "-rdynamic"))
         (libs (list "-pthread"))
         (output
          (string-append "tests/natives/" (basename source ".c"))))))
     `(("stress.c" ,maybe-sanitize-thread)
       ("stress-gc.c" ,maybe-sanitize-thread)
       ("tail-call.c" ())
       ("float.c" ())))))

(define-public test-address
  (guile-test-suite
   (script "tests/test-address.scm")))

(define-public test-asm
  (guile-test-suite
   (script "tests/test-asm.scm")))

(define-public test-canon
  (guile-test-suite
   (script "tests/test-canon.scm")))

(define-public test-compile-header
  (guile-test-suite
   (script "tests/test-compile-header.scm")))

(define-public test-configure
  (guile-test-suite
   (script "tests/test-configure.scm")))

(define-public test-disable
  (guile-test-suite
   (script "tests/test-disable.scm")))

(define-public test-disable-all
  (guile-test-suite
   (script "tests/test-disable-all.scm")))

(define-public test-drop
  (guile-test-suite
   (script "tests/test-drop.scm")))

(define-public test-drop-all
  (guile-test-suite
   (script "tests/test-drop-all.scm")))

(define-public test-dwarf
  (guile-test-suite
   (script "tests/test-dwarf.scm")))

(define-public test-enable
  (guile-test-suite
   (script "tests/test-enable.scm")))

(define-public test-enable-all
  (guile-test-suite
   (script "tests/test-enable-all.scm")))

(define-public test-examples
  (guile-test-suite
   (script "tests/test-examples.scm")))

(define-public test-fini
  (guile-test-suite
   (script "tests/test-fini.scm")))

(define-public test-ftrace
  (guile-test-suite
   (script "tests/test-ftrace.scm")))

(define-public test-init
  (guile-test-suite
   (script "tests/test-init.scm")))

(define-public test-integrity
  (guile-test-suite
   (script "tests/test-integrity.scm")))

(define-public test-linkage
  (guile-test-suite
   (script "tests/test-linkage.scm")))

(define-public test-manpages
  (guile-test-suite
   (script "tests/test-manpages.scm")))

(define-public test-misc
  (guile-test-suite
   (script "tests/test-misc.scm")))

(define-public test-natives
  (guile-test-suite
   (script "tests/test-natives.scm")))

(define-public test-resolve
  (guile-test-suite
   (script "tests/test-resolve.scm")))

(define-public test-states
  (guile-test-suite
   (script "tests/test-states.scm")))

(define-public test-unwind
  (guile-test-suite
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
