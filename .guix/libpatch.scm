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
  #:use-module (guix build-system gnu)
  #:use-module (guix git-download)
  #:use-module (guix gexp)
  #:use-module (guix licenses)
  #:use-module (guix packages)
  #:use-module (guix utils))

;;; Guix is using an old version of Capstone.  There's a pending patch to bump
;;; the version to 4.0.2.  In the mean time, we use our own version.
(define capstone%
  (package
    (inherit capstone)
    (name "capstone")
    (version "4.0.2")
    (source (origin
              (method git-fetch)
              (uri (git-reference
                    (url "https://github.com/aquynh/capstone")
                    (commit version)))
              (file-name (git-file-name name version))
              (sha256
               (base32
                "0y5g74yjyliciawpn16zhdwya7bd3d7b1cccpcccc2wg8vni1k2w"))))))

(define-public libpatch
  (package
    (name "libpatch")
    (version "1.0.1")
    (source
     (local-file ".." "libpatch" #:recursive? #t))
    (build-system gnu-build-system)
    (arguments
     `(#:phases
       (modify-phases %standard-phases
         (add-after 'unpack 'more-patch-source-shebangs
           (lambda _
             (substitute* '("pre-inst-env"
                            "tools/run-tests"
                            "tools/test-driver")
               (("/usr/bin/env") (which "env")))
             ;; Maybe delete .local.mk if from local source
             (catch #t
               (lambda ()
                 (invoke "rm" ".local.mk"))
               (const #t))))
         (replace 'configure
           (lambda* _
             (call-with-output-file ".config.mk"
               (lambda (port)
                 (format port "prefix=~a\n" %output))))))))
    (inputs (list capstone% liburcu))
    (native-inputs (list coreutils pkg-config gcc-toolchain-11 guile-3.0))
    (synopsis "Dynamic binary patcher")
    (description "libpatch is a lighweight c library that can be used by
tracers, debuggers and other tools for insertion of probes in a program at
runtime.  it has many strategies to minimize probe's overhead and maximize
possible coverage.  the library support many popular hardware architecture.")
    (home-page "https://gitlab.com/oldiob/libpatch")
    (license (list gpl2))))

;;; Note that this build is not deterministic because of ASAN.
(define-public libpatch/cov
  (package
    (inherit libpatch)
    (name "libpatch-cov")
    (arguments
     (append
      `(#:test-target "coverage-summary.txt")
      (substitute-keyword-arguments (package-arguments libpatch)
        ((#:phases phases)
         `(modify-phases ,phases
            (add-after 'install 'install-cov (lambda _ (invoke "make" "install-cov")))
            (replace 'configure
              (lambda* _
                (call-with-output-file ".config.mk"
                  (lambda (port)
                    (format port "
prefix=~a

DEBUG=-O0 -ggdb3 -DDEBUG

# False positive with liburcu
ASAN=-fsanitize=address,alignment,bounds,bounds-strict,null,signed-integer-overflow,undefined,vla-bound -ftrapv

COVERAGE=-fprofile-arcs -ftest-coverage

STATIC_ANALYSIS=-fanalyzer

CFLAGS=$(DEBUG) $(ASAN) $(COVERAGE) $(STATIC_ANALYSIS)" %output))))))))))

    (native-inputs
     (modify-inputs (package-native-inputs libpatch)
       (prepend lcov tar)))))

;; This greatly speed up tools using guix shell.
libpatch
