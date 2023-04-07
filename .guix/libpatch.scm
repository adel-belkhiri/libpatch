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
  #:use-module (gnu packages instrumentation)
  #:use-module (gnu packages libunwind)
  #:use-module (gnu packages llvm)
  #:use-module (gnu packages package-management)
  #:use-module (gnu packages pkg-config)
  #:use-module (gnu packages tex)
  #:use-module (gnu packages texinfo)
  #:use-module (guix build utils)
  #:use-module (guix build-system gnu)
  #:use-module (guix git-download)
  #:use-module (guix gexp)
  #:use-module (guix build gnu-build-system)
  #:use-module ((guix licenses) #:prefix license:)
  #:use-module (guix packages)
  #:use-module (guix platform)
  #:use-module (guix transformations)
  #:use-module (guix utils)
  #:use-module (srfi srfi-1)
  #:use-module (gnu packages cross-base))

(define-public libpatch/latest
  (package/inherit libpatch
    (name "libpatch-latest")
    (native-inputs
     (modify-inputs (package-native-inputs libpatch)
       (prepend coreutils lttng-ust gdb)))))

;;; Note that this build is not deterministic because of ASAN.
(define-public libpatch/asan
  (package/inherit libpatch/latest
    (name "libpatch-asan")
    (arguments
     (append
      `(#:phases
       (modify-phases %standard-phases
         (add-before 'configure 'configure-environment
           (lambda _ (setenv "ASAN_OPTIONS" "verify_asan_link_order=0")))))
      (substitute-keyword-arguments (package-arguments libpatch/latest)
        ((#:configure-flags flags)
         `(,@flags "CFLAGS=-O0 -ggdb3 -DDEBUG -fsanitize=address,alignment,bounds,bounds-strict,leak,null,signed-integer-overflow,undefined,vla-bound -ftrapv")))))
    (native-inputs
     (modify-inputs (package-native-inputs libpatch/latest)
       (prepend lcov tar guile-quickcheck)))))

(define-public libpatch/test
  (package/inherit libpatch
    (name "libpatch-test")))
