(use-modules
 ((config) #:prefix conf:)
 (.configure build)
 (.configure utils)
 (ice-9 exceptions)
 (ice-9 format)
 (ice-9 match)
 (ice-9 string-fun)
 (ice-9 threads)
 (srfi srfi-1)
 (srfi srfi-26)
 (tools common)
 (tools invoke))

;;; Configurations.
(when (getenv "BUILD_SERIAL")
  (set! parallel-build? #f))

(environ
 (cons*
  "GUILE_AUTO_COMPILE=0"
  "ASAN_OPTIONS=verify_asan_link_order=false"
  (string-append "TERM=" (or (getenv "TERM") "linux"))
  (string-append "GUILE_EXTENSIONS_PATH=" conf:builddir "/src/lib")
  conf:environ))

(srcdir conf:srcdir)
(builddir conf:builddir)
(c-toolchain conf:CC)
(c++-toolchain conf:CXX)
(guile-toolchain conf:GUILD_BIN)

(base-cppflags
 `(,(string-append "-I" conf:builddir)
   ,(string-append "-I" conf:srcdir "/include")
   "-include" ,(string-append conf:srcdir "/include/private/def.h")))

(base-cflags
 (append
  '("-O2"
    "-g"
    "-Wall" "-Wextra" "-Werror"
    "-Wno-unused-parameter"
    "-Wno-unused-function")
  (or (false-if-exception
       (string-split
        (variable-ref
         (module-variable (resolve-interface '(config))
                          'CFLAGS))
        #\space))
      '())))

;;; Helpers.
(define-syntax-rule (with-working-directory new-dir body ...)
  (let ((old-dir (getcwd)))
    (dynamic-wind
      (lambda () (chdir new-dir))
      (lambda () body ...)
      (lambda () (chdir old-dir)))))

;;; Sources.
(define guile-go-dir
  (string-append conf:libdir "/guile/3.0/site-ccache/libpatch"))

(define (source-file file)
  (string-append conf:srcdir "/" file))

(define rpath
  (string-append "-Wl,-rpath=" conf:libdir))

(define-syntax include-project
  (lambda (x)
    (syntax-case x ()
      ((_ file)
       #`(include-from-path
          #,(datum->syntax x (string-append
                              conf:srcdir "/.project/"
                              (syntax->datum #'file))))))))

(include-project "libpatch.scm")

(include-project "tests.scm")

(include-project "benchmarks.scm")

(include-project "tools.scm")

(include-project "bindings.scm")

(include-project "examples.scm")

(include-project "man-pages.scm")

(define every-outputs
  (append
   (list
    libpatch
    libtest
    libpatch-ftrace
    libpatch-coverage
    libpatch-integrity)
   benchmarks
   examples
   manpages
   native-tests
   guile-modules))

(define* (all)
  (require every-outputs))

(define (run-tests env)

  (define tests
    (map
     (cut string-append "tests/" <>)
     (filter
      (negate unspecified?)
      `("test-address.scm"
        "test-asm.scm"
        "test-canon.scm"
        "test-compile-header.scm"
        "test-configure.scm"
        "test-disable-all.scm"
        "test-disable.scm"
        "test-drop-all.scm"
        "test-drop.scm"
        "test-dwarf.scm"
        "test-enable-all.scm"
        "test-enable.scm"
        "test-examples.scm"
        "test-fini.scm"
        "test-ftrace.scm"
        "test-init.scm"
        "test-linkage.scm"
        "test-manpages.scm"
        "test-misc.scm"
        "test-resolve.scm"
        "test-states.scm"
        "test-unwind.scm"
        ;; Unsorted because it takes quite a while to run and it is nice to see
        ;; the overall result before starting the stronger tests.
        "test-natives.scm"
        "test-integrity.scm"))))

  (define test-driver
    (string-append conf:builddir "/scripts/test-driver"))

  (define (run-test name)
    (mkdir-p (string-append conf:builddir "/tests"))
    (let ((ret
           (success-value
            (system* env
                     test-driver
                     (string-append "--test-name=" conf:srcdir "/" name)
                     (string-append "--log-file=" conf:builddir "/" name ".log")
                     (string-append "--trs-file=" conf:builddir "/" name ".trs")
                     "--brief=no"
                     (string-append "--color-tests="
                                    (if (getenv "NOCOLOR")
                                        "no"
                                        "yes"))))))
      ret))

  (require (append examples native-tests))

  (exit
   (parameterize ((current-computation "tests"))
     (with-abort-on-sigint
      (lambda ()
        (fold logior EXIT_SUCCESS
              (map (cut run-test <>) tests)))))))

(define (check)
  (run-tests "./pre-inst-env"))

(define (install-check)
  (run-tests "./inst-env"))

(define (dist)
  (with-working-directory conf:srcdir
    (system* "git" "archive"
             "--format=tar.gz"
             "--prefix=libpatch/"
             (string-append "--output=" conf:builddir "/libpatch.tar.gz")
             "HEAD"
             conf:srcdir)))

(define (install)

  (define libpatch-includedir
    (string-append conf:includedir "/libpatch"))

  (define libpatch-includedir/arch
    (string-append libpatch-includedir "/" conf:arch))

  (define guile-scm-dir
    (string-append conf:datarootdir "/guile/site/3.0/libpatch"))

  ;; Binaries.
  (when conf:build-libpatch-ftrace
    (install! libpatch-ftrace)
    (install! "src/bin/patch-ftrace" conf:bindir))

  (when conf:build-libpatch-coverage
    (install! libpatch-coverage)
    (install! "src/bin/patch-coverage" conf:bindir))

  ;; Libraries.
  (install! libpatch)

  ;; pkg-config stuff.
  (install! "src/lib/pkgconfig/libpatch.pc"
            (string-append conf:libdir "/pkgconfig"))

  ;; Generic public header file.
  (install!
   (list
    (source-file "/include/libpatch/compat.h")
    (source-file "/include/libpatch/patch.h")
    (source-file "/include/libpatch/patch.hpp"))
   libpatch-includedir)

  ;; Architecture dependant public header file.
  (install! (source-file "/include/libpatch/x86_64/patch.h")
            libpatch-includedir/arch)

  ;; Man pages.
  (install! manpages))

(define (clean)
  (clean! every-outputs))

(define (run-benchmarks results-directory)

  (false-if-exception (mkdir results-directory))

  (let ((pre-inst-env (canonicalize-path "./pre-inst-env")))
    (with-working-directory results-directory

      (system* pre-inst-env "run-memory-usage-benchmark")
      (system* pre-inst-env "run-install-time-benchmark")

      (letrec ((threads (/ (current-processor-count) 2))
               (patches 4096)
               (spamming 1)
               (depth 128)
               (run-throughput-benchmark
                (lambda* (#:key (threads* 1) (patches* 1) (spamming* 1) (depth* 1))
                  (system
                   (format #f
                           "~a run-throughput-benchmark \
--threads=~d --patches=~d --spamming=~a --depth=~a"
                           pre-inst-env
                           (* threads* threads)
                           (* patches* patches)
                           (* spamming* spamming)
                           (* depth* depth))))))

        (run-throughput-benchmark)
        (run-throughput-benchmark #:threads* 2)
        (run-throughput-benchmark #:patches* 4)
        (run-throughput-benchmark #:spamming* (inf))
        (run-throughput-benchmark #:depth* 8))

      (system* pre-inst-env
               "run-micro-benchmark"
               "--output=micro-benchmark.png"
               "uprobe"
               "gdb"
               "base"
               "libpatch"
               "dyninst"
               "liteinst")
      (system* pre-inst-env
               "run-micro-benchmark"
               "--output=micro-benchmark-lite.png"
               "base"
               "libpatch"
               "dyninst"
               "liteinst")
      (system* pre-inst-env
               "run-micro-benchmark"
               "--output=micro-benchmark-ret.png"
               "uprobe-ret"
               "uftrace"
               "base"
               "libpatch-ret"
               "dyninst-ret"
               "liteinst-ret")
      (system* pre-inst-env
               "run-micro-benchmark"
               "--output=micro-benchmark-ret-lite.png"
               "uftrace"
               "base"
               "libpatch-ret"
               "dyninst-ret"
               "liteinst-ret")

      (system* pre-inst-env
               "run-coverage-benchmark"
               "--parallel"
               "--failure-position=coverage-position.txt"
               "--failure-mnemonic=coverage-mnemonic.txt"
               "--summary=coverage-summary.txt"))))

(define (repl)
  (use-modules
   (ice-9 top-repl))
  (load-user-init)
  (top-repl))

(define (main args)

  (define (usage exit-code)
    (format (current-output-port) "\
Usage: ~a ACTION

ACTION:
  all         build everything
  check       run test suites
  clean       clean build directory
  install     install libraries and programs
  help        display this message

" (car (program-arguments)))
    (exit exit-code))

  (with-exception-handler
      (lambda (exn)
        (if (eq? 'quit (exception-kind exn))
            (raise-exception exn)
            (begin
              (print-exception (current-error-port)
                               #f
                               (exception-kind exn)
                               (exception-args exn))
              (primitive-exit EXIT_FAILURE))))
    (lambda ()
      (match (cadr args)
        ("all" (all))
        ("run-benchmarks" (run-benchmarks "benchmarks-results"))
        ("clean" (clean))
        ("check" (check))
        ("dist" (dist))
        ("help" (usage EXIT_SUCCESS))
        ("install" (install))
        ("installcheck" (install-check))
        ("repl" (repl))
        (cmd
         (parameterize ((current-output-port (current-error-port)))
           (format (current-error-port) "Invalid argument `~a'.\n" cmd)
           (usage EXIT_FAILURE)))))))
