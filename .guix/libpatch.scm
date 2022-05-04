;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

(define-module (libpatch)
  #:use-module (gnu packages)
  #:use-module (gnu packages base)
  #:use-module (gnu packages code)
  #:use-module (gnu packages commencement)
  #:use-module (gnu packages datastructures)
  #:use-module (gnu packages elf)
  #:use-module (gnu packages engineering)
  #:use-module (gnu packages gdb)
  #:use-module (gnu packages guile)
  #:use-module (gnu packages llvm)
  #:use-module (gnu packages package-management)
  #:use-module (gnu packages pkg-config)
  #:use-module (gnu packages tex)
  #:use-module (gnu packages texinfo)
  #:use-module (guix build utils)
  #:use-module (guix build-system gnu)
  #:use-module (guix git-download)
  #:use-module (guix gexp)
  #:use-module (guix licenses)
  #:use-module (guix packages)
  #:use-module (guix utils))

(define-public libpatch
  (package
    (name "libpatch")
    (version "1.1.0")
    (source
     (local-file ".." "libpatch"
                 #:recursive? #t
                 #:select?  (lambda (filename . _)
                                (not
                                 (or
                                  (string-contains filename ".git")
                                  (string-suffix? ".so" filename)
                                  (string-suffix? ".o" filename)
                                  (string-suffix? ".d" filename)
                                  (string-suffix? ".go" filename)
                                  (string= (basename filename) ".local.mk"))))))
    (build-system gnu-build-system)
    (arguments
     `(#:phases
       (modify-phases %standard-phases
         (add-after 'unpack 'more-patch-source-shebangs
           (lambda _
             (substitute* '("pre-inst-env"
                            "tools/run-tests"
                            "tools/test-driver"
                            "tools/compile-scheme")
               (("/usr/bin/env") (which "env")))))
         (replace 'configure
           (lambda* _
             (call-with-output-file ".config.mk"
               (lambda (port)
                 (format port "prefix=~a\n" %output))))))))
    (inputs (list capstone elfutils librseq liburcu))
    (native-inputs
     (list
      coreutils
      gcc-toolchain-11
      guile-3.0
      pkg-config
      texinfo
      texi2html
      texlive))
    (native-search-paths
     (list (search-path-specification
            (variable "GUILE_EXTENSIONS_PATH")
            (files '("lib/guile/3.0/extensions")))))
    (synopsis "Dynamic binary patcher")
    (description "libpatch is a lighweight c library that can be used by
tracers, debuggers and other tools for insertion of probes in a program at
runtime.  it has many strategies to minimize probe's overhead and maximize
possible coverage.  the library support many popular hardware architecture.")
    (home-page "https://gitlab.com/oldiob/libpatch")
    (license (list lgpl2.1 expat gpl3+))))

(define-public libpatch/clang
  (package
    (inherit libpatch)
    (name "libpatch-clang")
    (arguments
     (substitute-keyword-arguments (package-arguments libpatch)
       ((#:phases phases)
        `(modify-phases ,phases
           (replace 'configure
             (lambda* _
               (call-with-output-file ".config.mk"
                 (lambda (port)
                   (format port "
prefix=~a
CC=clang
" %output)))))))))
    (native-inputs
     (modify-inputs (package-native-inputs libpatch)
       (delete "gcc-toolchain")
       (prepend clang-toolchain-13)))))

;;; Note that this build is not deterministic because of ASAN.
(define-public libpatch/cov
  (package
    (inherit libpatch)
    (name "libpatch-cov")
    (arguments
     (append
      `(#:test-target "coverage-extended")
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

COVERAGE=-fprofile-arcs -ftest-coverage

CFLAGS=$(DEBUG) $(COVERAGE)" %output))))))))))

    (native-inputs
     (modify-inputs (package-native-inputs libpatch)
       (prepend lcov tar)))))

;; This greatly speed up tools using guix shell.
libpatch
