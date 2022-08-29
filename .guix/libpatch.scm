;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

(define-module (libpatch)
  #:use-module (gnu packages)
  #:use-module (gnu packages base)
  #:use-module (gnu packages code)
  #:use-module (gnu packages commencement)
  #:use-module (gnu packages compression)
  #:use-module (gnu packages datastructures)
  #:use-module (gnu packages elf)
  #:use-module (gnu packages engineering)
  #:use-module (gnu packages gdb)
  #:use-module (gnu packages guile)
  #:use-module (gnu packages guile-xyz)
  #:use-module (gnu packages llvm)
  #:use-module (gnu packages package-management)
  #:use-module (gnu packages pkg-config)
  #:use-module (gnu packages tex)
  #:use-module (gnu packages texinfo)
  #:use-module (guix build utils)
  #:use-module (guix build-system gnu)
  #:use-module (guix git-download)
  #:use-module (guix gexp)
  #:use-module ((guix licenses) #:prefix licenses:)
  #:use-module (guix packages)
  #:use-module (guix utils)
  #:use-module (srfi srfi-1))

(define (debug-inputs-for-tests)
  (append-map (lambda (pkg)
                (list pkg (list pkg "debug")))
              (list
               coreutils
               gnu-make
               guile-3.0)))

(define* (make-libpatch-package toolchain #:optional (name "libpatch"))
  (package
    (name name)
    (version "1.2.0")
    (source
     (local-file ".." "libpatch"
                 #:recursive? #t
                 #:select?  (lambda (filename . _)
                              (not
                               (or
                                (string-contains filename ".git")
                                (string-contains filename "workflow")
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
                            "tools/run-fuzz-tests"
                            "tools/test-driver"
                            "tools/compile-scheme"
                            "tools/ftrace")
               (("/usr/bin/env") (which "env")))))
         (replace 'configure
           (lambda* _
             (call-with-output-file ".config.mk"
               (lambda (port)
                 (format port "prefix=~a\n" %output))))))))
    (inputs (list capstone elfutils librseq liburcu))
    (outputs '("out" "debug"))
    (native-inputs
     (append
      (list
       coreutils
       (list elfutils "bin")
       toolchain
       guile-3.0
       pkg-config
       texinfo
       texi2html
       texlive
       zlib)
      (debug-inputs-for-tests)))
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
    (license (list licenses:lgpl2.1 licenses:expat licenses:gpl3+))))

(define-public libpatch-gcc-12
  (make-libpatch-package gcc-toolchain-12 "libpatch-gcc-12"))

(define-public libpatch
  (make-libpatch-package gcc-toolchain-11))

;;; Note that this build is not deterministic because of ASAN.
(define-public libpatch/asan
  (package
    (inherit libpatch)
    (name "libpatch-asan")
    (outputs '("out"))
    (arguments
     (append
      `(#:test-target "check-everything")
      (substitute-keyword-arguments (package-arguments libpatch)
        ((#:phases phases)
         `(modify-phases ,phases
            (replace 'configure
              (lambda* _
                (call-with-output-file ".config.mk"
                  (lambda (port)
                    (format port "
prefix=~a

ASAN=-fsanitize=address,alignment,bounds,bounds-strict,null,signed-integer-overflow,undefined,vla-bound -ftrapv

DEBUG=-O0 -ggdb3 -DDEBUG

CFLAGS=$(DEBUG) $(ASAN)" %output))))))))))

    (native-inputs
     (modify-inputs (package-native-inputs libpatch)
       (prepend lcov tar guile-quickcheck)))))

(define-public libpatch/cov
  (package
    (inherit libpatch)
    (name "libpatch-cov")
    (outputs '("out"))
    (arguments
     (append
      `(#:test-target "check-everything")
      (substitute-keyword-arguments (package-arguments libpatch)
        ((#:phases phases)
         `(modify-phases ,phases
            (replace 'install (lambda _ (invoke "make" "install-cov")))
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
       (prepend lcov tar guile-quickcheck)))))

;; This greatly speed up tools using guix shell.
libpatch
