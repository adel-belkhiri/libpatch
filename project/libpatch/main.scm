;;; SPDX-License-Identifier: GPL-3.0-or-later
;;; SPDX-FileCopyrightText: 2024 Olivier dion <odion@efficios.com>
(define-module (project libpatch main)
  #:use-module ((config) #:prefix conf:)
  #:use-module (project build)
  #:use-module (project build c)
  #:use-module (project build guile)
  #:use-module (project utils list)
  #:use-module (project utils version)
  #:export (main))

;;; Commentary:
;;;
;;; This module configure the process with the configuration generated.  It then
;;; invoke the REPL entry point, which will load other modules.
;;;
;;; This level of indirection is necessary to avoid loading modules with object
;;; that reference the configuration before changing it.
;;;
;;; Code:

;;; Prior to 3.0.10, `(environ)' was passing a GC allocated list of strings to
;;; libc.  However, libc could extend this list by allocating a new one on the
;;; heap and copying the old list in it.  The GC then marks for reclamation the
;;; strings in the original list resutling in garbage.  To prevent this
;;; reclamation, store the environ in a global variable before using it.
(define !protect-from-gc! (make-guardian))

(define (main)

  ;; Set the process environment to what it was when configured.  This allow to
  ;; build the project even when in a different environment, e.g. a different
  ;; Guix profile.
  ;;
  ;; Some varibles are manualy set because they are known to be problematic:
  ;;
  ;;   GUILE_AUTO_COMPILE: Prevent auto-compiling when not expected.
  ;;
  ;;   GUILE_EXTENSIONS_PATH: Can not be set by Guile toolchain on the command
  ;;   line.  Set it here before spawning other threads.
  ;;
  ;;   ASAN_OPTIONS: The way Libpatch works, this verification from ASAN must be
  ;;   avoided.
  ;;
  ;;   TERM: Keep current terminal to avoid breaking things or set to `linux' by
  ;;   default.
  (let ((new-environ
         (append
          `("GUILE_AUTO_COMPILE=0"
            ,(string-append "GUILE_EXTENSIONS_PATH=" conf:builddir "/src/lib:" conf:builddir "/tests")
            ,(string-append "LD_LIBRARY_PATH=" conf:builddir "/src/lib:" conf:builddir "/tests")
            "ASAN_OPTIONS=verify_asan_link_order=false"
            ,(string-append "TERM=" (or (getenv "TERM") "linux")))
          (cond-list conf:environ
            ((getenv "NO_COLOR") "NO_COLOR=1")))))
    (if (string-version<? (version) "3.0.10")
        (for-each
         (lambda (env)
           (!protect-from-gc! env)
           (putenv env))
         new-environ)
        (environ new-environ))
        (parameterize ((srcdir conf:srcdir)
                       (builddir conf:builddir)
                       (current-c-toolchain conf:CC)
                       (current-cxx-toolchain conf:CXX)
                       (current-guile-toolchain conf:GUILD_BIN)
                       (current-base-cppflags
                        (list (string-append "-I" conf:builddir)
                              (string-append "-I" conf:srcdir "/include")
                              "-include" (string-append conf:srcdir "/include/private/def.h")))
                       (current-base-cflags
                        (append
                         '("-O2"
                           "-g"
                           "-Wall" "-Wextra" "-Werror"
                           "-Wno-unused-parameter"
                           "-Wno-unused-function")
                         (or (false-if-exception
                              (string-split
                               (variable-ref
                                (module-variable (resolve-interface '(config))
                                                 'CFLAGS))
                               #\space))
                             '())))
                       (current-base-cxxflags
                        (append
                         '("-O2"
                           "-g"
                           "-Wall" "-Wextra" "-Werror"
                           "-Wno-unused-parameter"
                           "-Wno-unused-function")
                         (or (false-if-exception
                              (string-split
                               (variable-ref
                                (module-variable (resolve-interface '(config))
                                                 'CXXFLAGS))
                               #\space))
                             '())))
                       (current-base-ldflags
                        (list (string-append "-Wl,-rpath=" conf:libdir))))
          ;; Forward to the REPL after configuration.
          (let ((entrypoint (module-ref (resolve-interface '(project libpatch ui))
                                        'entrypoint)))
            (entrypoint (program-arguments))))))
