;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2023 Olivier Dion <odion@efficios.com>

(use-modules
 (guix download)
 (guix packages)
 (guix transformations)
 (guix utils)
 (ice-9 match)
 (srfi srfi-1))

(include "libpatch.scm")

(define (package-with-debug-info p)
  (if (member "debug" (package-outputs p))
      (list p "debug")
      (let ((name (package-name p)))
        ((options->transformation
          `((with-debug-info . ,name)
            (without-tests . ,name)))
         p))))

(define-syntax-rule (@gnu module name)
  (@ (gnu packages module) name))

(define-syntax-rule (@gnu/debug module name)
  (package-with-debug-info (@gnu module name)))

(define-syntax-rule (@gnu/debug-if-extra module name)
  (if need-extra-packages?
      (@gnu/debug module name)
      (@gnu module name)))

(define-syntax-rule (@gnu-if-extra module name)
  (if need-extra-packages?
      (@gnu/debug module name)
      #f))

(define gnuplot-6.0.3
  (let ((gnuplot (@ (gnu packages maths) gnuplot)))
    (package/inherit gnuplot
      (version "6.0.3")
      (source (origin
               (method url-fetch)
               (uri (string-append "mirror://sourceforge/gnuplot/gnuplot/"
                                   version "/gnuplot-"
                                   version ".tar.gz"))
               (sha256
                (base32 "1asiy9vlx0sw6v2wwvizka92jvbznhyz3csjh59x90s0ijpy6lpc"))))
      )))

(define need-extra-packages?
  (and (getenv "LIBPATCH_GUIX_EXTRA_PACKAGES") #t))

(concatenate-manifests
 (list
  (package->development-manifest libpatch/checkout)
  (packages->manifest (list gnuplot-6.0.3))
  (packages->manifest
   (fold
    (lambda (x lst)
      (match x
        ((? package? p)
         (cons p lst))
        (((? package? p) "debug")
         (cons* p (list p "debug") lst))))
    '()
    (filter
     identity
     (list
      (@gnu code lcov)
      (@gnu emacs emacs-no-x)
      (@gnu gdb gdb)
      (@gnu guile guile-readline)
      (@gnu guile-xyz guile-colorized)
                                        ;    (@gnu instrumentation lttng-tools)
      (@gnu instrumentation lttng-ust)
      (@gnu instrumentation uftrace)
      (@gnu less less)
      (@gnu linux csmith)
      (@gnu linux perf)
      (@gnu linux procps)
      (@gnu linux strace)
      (@gnu man man-db)
      (@gnu pretty-print source-highlight)
      (@gnu linux util-linux)
      (@gnu-if-extra curl curl)
      (@gnu-if-extra databases mysql)
      (@gnu-if-extra disk parted)
      (@gnu-if-extra glib dbus)
      (@gnu-if-extra gnuzilla mozjs)
      (@gnu-if-extra image libpng)
      (@gnu-if-extra image-processing opencv)
      (@gnu-if-extra mpi openmpi)
      (@gnu-if-extra networking wireshark)
      (@gnu-if-extra package-management rpm)
      (@gnu-if-extra python python)
      (@gnu-if-extra qt qtbase)
      (@gnu-if-extra sqlite sqlite)
      (@gnu-if-extra tls gnutls)
      (@gnu-if-extra video ffmpeg)
      (@gnu-if-extra web httpd)
      (@gnu-if-extra web nginx)
      (@gnu/debug-if-extra compression xz)
      (@gnu/debug base coreutils)
      (@gnu/debug-if-extra base glibc)
      (@gnu/debug-if-extra version-control git)
      (@gnu instrumentation dyninst)
      frida-gum
      liteinst))))))
