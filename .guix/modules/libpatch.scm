;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

(define-module (libpatch)
  #:use-module (ice-9 exceptions)
  #:use-module (gnu packages)
  #:use-module (gnu packages base)
  #:use-module (gnu packages code)
  #:use-module (gnu packages commencement)
  #:use-module (gnu packages compression)
  #:use-module (gnu packages datastructures)
  #:use-module (gnu packages elf)
  #:use-module (gnu packages emacs)
  #:use-module (gnu packages engineering)
  #:use-module (gnu packages gdb)
  #:use-module (gnu packages guile)
  #:use-module (gnu packages guile-xyz)
  #:use-module (gnu packages instrumentation)
  #:use-module (gnu packages libunwind)
  #:use-module (gnu packages linux)
  #:use-module (gnu packages llvm)
  #:use-module (gnu packages man)
  #:use-module (gnu packages package-management)
  #:use-module (gnu packages pkg-config)
  #:use-module (gnu packages python)
  #:use-module (gnu packages tex)
  #:use-module (gnu packages texinfo)
  #:use-module (guix build utils)
  #:use-module (guix build-system cmake)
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


;;; Helpers.
(define vcs-root
  (letrec ((find-git
            (lambda (root)
              (if (false-if-exception (canonicalize-path (string-append root "/.git")))
                  (canonicalize-path root)
                  (let ((parent (dirname root)))
                    (if (string=? parent root)
                        #f
                        (find-git parent)))))))
    (and=>
     (or (current-source-directory)
         (assq-ref (current-source-location) 'filename)
         (raise-exception
          (make-exception
           (make-external-error)
           (make-exception-with-origin 'source-location)
           (make-exception-with-message "could not find filename source location"))))
     (compose find-git canonicalize-path))))

(define vcs-file?
  (or (git-predicate vcs-root)
      (const #t)))


;;; Libpatch package.
(define libolx
  (package
    (name "libolx")
    (version "1.8.1")
    (source (origin
              (method git-fetch)
              (uri (git-reference
                    (url "https://git.sr.ht/~old/libolx")
                    (commit (string-append "v" version))))
              (file-name (git-file-name name version))
              (sha256
               (base32
                "1k8a268xka41hfh01v3vj9sd9vyvlkq97wpfckiikj4rpwqxn01j"))))
    (build-system gnu-build-system)
    (propagated-inputs
     (list capstone liburcu))
    (native-inputs
     (list
      csmith
      elfutils
      guile-3.0-latest
      pkg-config
      zlib))
    (arguments
     '(#:configure-flags '("CFLAGS=-O0 -ggdb3")))
    (outputs '("out" "debug"))
    (synopsis "")
    (description "")
    (home-page "https://git.sr.ht/~old/libolx")
    (license (list license:lgpl2.1 license:expat license:gpl3+))))

(define-public libpatch/checkout
  (package
    (name "libpatch")
    (version "checkout")
    (source (local-file vcs-root "libpatch-checkout"
                        #:recursive? #t
                        #:select? vcs-file?))
    (build-system gnu-build-system)
    (arguments
     `(#:configure-flags
       (list
        (string-append
         "--target="
         ,(platform-linux-architecture
           (lookup-platform-by-target-or-system
            (or
             (%current-target-system)
             (%current-system))))))))
    (inputs
     (list
      capstone
      elfutils
      libolx
      liburcu))
    (native-inputs
     (list coreutils
           ;; test-ftrace.scm
           (list coreutils "debug")
           emacs-no-x
           (list guile-3.0-latest "debug")
           (list gnu-make "debug")

           ;; For eu-nm in test-ftrace.scm.
           (list elfutils "bin")

           lttng-ust
           (list libolx "debug")

           guile-3.0-latest
           gnu-make
           man-db
           pkg-config
           ;; zlib is required by libdw.  This can be removed if zlib is put
           ;; as a propagated-input of elfutils.
           zlib))
    (synopsis "Dynamic binary patcher")
    (description
     "libpatch is a lightweight C library that can be used by tracers,
debuggers and other tools for insertion of probes in a program at runtime.  It
has many strategies to minimize probe overhead and maximize possible
coverage.")
    (home-page "https://git.sr.ht/~old/libpatch")
    (license (list license:lgpl2.1 license:expat license:gpl3+))
    ;; Libpatch only supports instrumentation for x86_64 right now.  Augment
    ;; that list in further version.
    (supported-systems (list "x86_64-linux"))))


;;; Libpatch variants.
;;; Note that this build is not deterministic because of ASAN.
(define-public libpatch/asan
  (package/inherit libpatch/checkout
    (name "libpatch-asan")
    (arguments
     (substitute-keyword-arguments
         (package-arguments libpatch/checkout)
       ((#:configure-flags flags)
        `(,@flags "CFLAGS=-O2 -ggdb3 -DDEBUG -fsanitize=address,alignment,bounds,bounds-strict,leak,null,signed-integer-overflow,undefined,vla-bound -ftrapv"))))))

(define-public libpatch/ubsan
  (package/inherit libpatch/checkout
    (name "libpatch-ubsan")
    (arguments
     (substitute-keyword-arguments
         (package-arguments libpatch/checkout)
       ((#:configure-flags flags)
        `(,@flags "CFLAGS=-fsanitize=undefined -fsanitize=shift-exponent -fsanitize=shift-base -fsanitize=integer-divide-by-zero -fsanitize=unreachable -fsanitize=vla-bound -fsanitize=null -fsanitize=return -fsanitize=signed-integer-overflow -fsanitize=bounds -fsanitize=bounds-strict -fsanitize=alignment -fsanitize=object-size -fsanitize=float-divide-by-zero -fsanitize=float-cast-overflow -fsanitize=nonnull-attribute -fsanitize=returns-nonnull-attribute -fsanitize=bool -fsanitize=enum -fsanitize=vptr -fsanitize=pointer-overflow -fsanitize=builtin -fno-sanitize-recover=all -O2 -ggdb3 -DDEBUG"))))))

(define-public libpatch/tsan
  (package/inherit libpatch/checkout
    (name "libpatch-tsan")
    (arguments
     (substitute-keyword-arguments
         (package-arguments libpatch/checkout)
       ((#:configure-flags flags)
        `(,@flags "--enable-tsan-on-native-benchmarks -O2 -ggdb3"))))))

(define liteinst
  (let ((commit "88deb2d9a3d314163fd848276bbc07699a4605ab")
        (revision "10"))
    (package
      (name "liteinst")
      (version (git-version "1.0" revision commit))
      (source (origin
                (method git-fetch)
                (uri (git-reference
                      (url "https://github.com/oldiob/liteinst.git")
                      (commit commit)))
                (file-name (git-file-name name version))
                (sha256
                 (base32
                  "03j7m6v22s5gxvlqhb5xhv5zxa4a77d02ik8514wn47wkngwqyqm"))))
      (build-system gnu-build-system)
      (arguments
       `(#:tests? #f
         #:make-flags
         (list
          (string-append "PREFIX=" (assoc-ref %outputs "out"))
          "CC=gcc"
          "CXX=g++"
          "CFLAGS=-O2 -g -DNDEBUG")
         #:phases
         (modify-phases %standard-phases
           (delete 'configure))))
      (synopsis "")
      (description "")
      (home-page "")
      (license (list license:asl2.0))
      (supported-systems (list "x86_64-linux" "aarch64-linux-gnu")))))


;; Return libpatch-checkout.
libpatch/checkout
