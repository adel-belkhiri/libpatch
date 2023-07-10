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
     (substitute-keyword-arguments
      (package-arguments libpatch/latest)
      ((#:configure-flags flags)
       `(,@flags "CFLAGS=-O2 -ggdb3 -DDEBUG -fsanitize=address,alignment,bounds,bounds-strict,leak,null,signed-integer-overflow,undefined,vla-bound -ftrapv"))))
    (native-inputs
     (modify-inputs (package-native-inputs libpatch/latest)
       (prepend lcov tar guile-quickcheck)))))

(define-public libpatch/ubsan
  (package/inherit libpatch/latest
    (name "libpatch-ubsan")
    (arguments
     (substitute-keyword-arguments
      (package-arguments libpatch/latest)
      ((#:configure-flags flags)
       `(,@flags "CFLAGS=-fsanitize=undefined -fsanitize=shift-exponent -fsanitize=shift-base -fsanitize=integer-divide-by-zero -fsanitize=unreachable -fsanitize=vla-bound -fsanitize=null -fsanitize=return -fsanitize=signed-integer-overflow -fsanitize=bounds -fsanitize=bounds-strict -fsanitize=alignment -fsanitize=object-size -fsanitize=float-divide-by-zero -fsanitize=float-cast-overflow -fsanitize=nonnull-attribute -fsanitize=returns-nonnull-attribute -fsanitize=bool -fsanitize=enum -fsanitize=vptr -fsanitize=pointer-overflow -fsanitize=builtin -O2 -ggdb3 -DDEBUG"))))
    (native-inputs
     (modify-inputs (package-native-inputs libpatch/latest)
       (prepend lcov tar guile-quickcheck)))))

(define-public libpatch/tsan
  (package/inherit libpatch/latest
    (name "libpatch-tsan")
    (arguments
     (substitute-keyword-arguments
      (package-arguments libpatch/latest)
      ((#:configure-flags flags)
       `(,@flags "--enable-tsan-on-native-benchmarks -O2 -ggdb3"))))
    (native-inputs
     (modify-inputs (package-native-inputs libpatch/latest)
       (prepend lcov tar guile-quickcheck)))))

(define-public libpatch/test
  (package/inherit libpatch
                   (name "libpatch-test")))
