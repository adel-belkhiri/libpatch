(define-module (libpatch)
  #:use-module (gnu packages)
  #:use-module (gnu packages base)
  #:use-module (gnu packages code)
  #:use-module (gnu packages commencement)
  #:use-module (gnu packages datastructures)
  #:use-module (gnu packages engineering)
  #:use-module (gnu packages gdb)
  #:use-module (gnu packages guile)
  #:use-module (gnu packages pkg-config)
  #:use-module (guix build utils)
  #:use-module (guix git-download)
  #:use-module (guix gexp)
  #:use-module (guix packages)
  #:use-module (guix licenses)
  #:use-module (guix build-system gnu))

(define-public libpatch
  (package
    (name "libpatch")
    (version "1.1")

    (source
     (local-file ".." "libpatch" #:recursive? #t))

    (build-system gnu-build-system)
    (arguments
     `(#:make-flags
       (list
        (string-append "prefix=" %output))
       #:phases
       (modify-phases %standard-phases
         (replace 'configure
           (lambda* _
             (call-with-output-file ".config.mk"
               (lambda (port)
                 (format port "CFLAGS=-O0 -g\n")))))
         (add-after 'unpack 'more-patch-source-shebangs
           (lambda _
             (substitute* '("pre-inst-env"
                            "tools/run-tests"
                            "tools/test-driver")
               (("/usr/bin/env") (which "env"))))))))
    (inputs (list capstone liburcu))
    (native-inputs (list coreutils pkg-config gcc-toolchain-11 guile-3.0))
    (synopsis "")
    (description "")
    (home-page "")
    (license (list gpl2))))
