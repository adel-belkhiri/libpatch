(define-module (project libpatch commands)
  #:use-module ((config) #:prefix conf:)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (project build)
  #:use-module (project build test-suite)
  #:use-module (project libpatch build benchmarks)
  #:use-module (project libpatch build bindings)
  #:use-module (project libpatch build examples)
  #:use-module (project libpatch build libraries)
  #:use-module (project libpatch build man-pages)
  #:use-module (project libpatch build tests)
  #:use-module (project utils environ)
  #:use-module (ice-9 threads)
  #:export (build-project
            clean-project
            check-project
            check-project/installed
            dist-project
            install-project
            uninstall-project))

(define (every-outputs)
  (append
   (list
    libpatch
    libpatch-ftrace
    libpatch-coverage
    libpatch-integrity
    libtest)
   benchmarks
   examples
   man-pages
   native-tests
   bindings))

(define (build-project)
  (require (every-outputs)))

(define (clean-project)
  (clean! (every-outputs)))

(define (check test environment)
  (parameterize ((current-testing-environment environment))
    (require (list test))))

(define +pre-inst-env+
  (list
   (make-environ-path "GUILE_EXTENSIONS_PATH"
                      (string-append conf:builddir "/src/lib")
                      (string-append conf:builddir "/tests"))
   (make-environ-path "LD_LIBRARY_PATH"
                      (string-append conf:builddir "/src/lib")
                      (string-append conf:builddir "/tests"))
   (make-environ-path "MANPATH"
                      (string-append conf:builddir "/doc/man"))
   (prepend-environ-path "C_INCLUDE_PATH"
                         (string-append conf:srcdir "/include"))
   (prepend-environ-path "PATH"
                         (string-append conf:builddir "/src/bin"))))

(define* (check-project #:optional (environment +pre-inst-env+))
  (parameterize ((current-testing-environment environment))
    (require (all-tests))))

(define +inst-env+
  (list
   (make-environ-path "GUILE_EXTENSIONS_PATH"
                      conf:libdir
                      (string-append conf:builddir "/tests"))
   (make-environ-path "LD_LIBRARY_PATH"
                      conf:libdir
                      (string-append conf:builddir "/tests"))
   (make-environ-path "MANPATH" conf:mandir)
   (make-environ-path "C_INCLUDE_PATH" conf:includedir)
   (make-environ-path "CC" conf:CC)
   (prepend-environ-path "PATH" conf:bindir conf:sbindir)))

(define (check-project/installed)
  (check-project +inst-env+))

(define (dist-project)
  (system* "git" "-C" conf:srcdir
           "archive"
           "--format=tar.gz"
           "--prefix=libpatch/"
           (string-append "--output=" conf:builddir "/libpatch.tar.gz")
           "HEAD"
           conf:srcdir))

(define* (install-project #:key strip? (install! install!))

  (define (install-binaries)
    (install! "src/bin/patch-coverage" conf:bindir)
    (install! "src/bin/patch-ftrace" conf:bindir)
    (install! "src/bin/patch-integrity" conf:bindir))

  (define (install-libraries)

    (define libraries
      (list libpatch
            libpatch-coverage
            libpatch-ftrace
            libpatch-integrity))


    (if strip?
        (install/strip! libraries)
        (install! libraries)))

  (define (install-headers)

    (define libpatch-includedir
      (string-append conf:includedir "/libpatch"))

    (define libpatch-includedir/arch
      (string-append libpatch-includedir "/" conf:arch))

    (define (source-file path)
      (string-append conf:srcdir path))

    (install!
     (list
      (source-file "/include/libpatch/compat.h")
      (source-file "/include/libpatch/patch.h")
      (source-file "/include/libpatch/patch.hpp"))
     libpatch-includedir)

    (install! (source-file "/include/libpatch/x86_64/patch.h")
              libpatch-includedir/arch))

  (define (install-documentation)
    (install! man-pages))

  (define (install-misc)
    (install! "src/lib/pkgconfig/libpatch.pc"
              (string-append conf:libdir "/pkgconfig")))

  (install-libraries)
  (install-headers)
  (install-binaries)
  (install-documentation)
  (install-misc))

(define (uninstall-project)
  (install-project #:install! uninstall!))
