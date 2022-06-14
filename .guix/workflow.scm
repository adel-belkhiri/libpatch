;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

(define-module (workflow)
  #:use-module (gnu packages admin)
  #:use-module (gnu packages cpp)
  #:use-module (gnu packages compression)
  #:use-module (gnu packages curl)
  #:use-module (gnu packages databases)
  #:use-module (gnu packages emacs)
  #:use-module (gnu packages engineering)
  #:use-module (gnu packages glib)
  #:use-module (gnu packages gnuzilla)
  #:use-module (gnu packages graphics)
  #:use-module (gnu packages gstreamer)
  #:use-module (gnu packages image)
  #:use-module (gnu packages imagemagick)
  #:use-module (gnu packages image-processing)
  #:use-module (gnu packages linux)
  #:use-module (gnu packages networking)
  #:use-module (gnu packages perl)
  #:use-module (gnu packages pulseaudio)
  #:use-module (gnu packages python)
  #:use-module (gnu packages sqlite)
  #:use-module (gnu packages version-control)
  #:use-module (gnu packages video)
  #:use-module (gnu packages vim)
  #:use-module (gnu packages web)
  #:use-module (guix build utils)
  #:use-module (guix gexp)
  #:use-module (guix packages)
  #:use-module (guix utils))

(define-syntax define-wf-package
  (lambda (x)

    (define (pkg->wf-pkg id)
      (datum->syntax id
                     (symbol-append (syntax->datum id) '-wf)))

    (define (id->string id)
      (datum->syntax id
                     (symbol->string (syntax->datum id))))

    (syntax-case x ()
      ((_ pkg)
       (with-syntax ((wf-pkg (pkg->wf-pkg #'pkg)))
         #`(define-public wf-pkg
             (package
               (inherit pkg)
               (name #,(id->string #'wf-pkg))
               (outputs (cons "debug" (package-outputs pkg))))))))))

(define-syntax-rule (define-wf-packages packages ...)
  (begin
    (define-wf-package packages) ...))

(define-wf-packages
  blender
  bpftrace
  curl
  dbus
  emacs
  git
  gstreamer
  httpd
  imagemagick
  libpng
  mysql
  nginx
  opencv
  perl
  poco
  pulseaudio
  python
  radare2
  sqlite
  squid
  tcpdump
  wireshark
  xz)

(define-public ffmpeg-wf
  (package/inherit ffmpeg
    (name "ffmpeg-wf")
    (arguments
     (substitute-keyword-arguments (package-arguments ffmpeg)
       ((#:configure-flags flags ''())
        #~(cons "--disable-stripping" #$flags))))
    (outputs '("out" "debug"))))

(define-public vim-wf
  (package/inherit vim
    (name "vim-wf")
    (arguments
     (substitute-keyword-arguments (package-arguments vim)
       ((#:configure-flags flags)
        `(cons "-g" ,flags))
       ((#:phases phases)
        `(modify-phases ,phases
           (add-before 'configure 'no-strip
             (lambda _
               (substitute* "src/Makefile"
                 (("#STRIP = /bin/true") "STRIP = true"))))))))
    (outputs '("out" "debug"))))

(define-public mozjs-wf
  (package/inherit mozjs
    (name "mozjs-wf")
    (arguments
     (substitute-keyword-arguments (package-arguments mozjs)
       ((#:configure-flags flags)
        #~(append #$flags
                  '("--enable-debug"
                    "--enable-debug-symbols")))))
    (outputs '("out" "debug"))))
