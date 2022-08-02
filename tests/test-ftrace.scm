(define-module (tests test-ftrace)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (libpatch patch)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64))

(define (shell$% cmd)
  (let* ((port (open-input-pipe cmd))
         (result (get-line port)))
    (close-port port)
    result))

(define-syntax-rule (shell$ fmt args ...)
  (shell$% (format #f fmt args ...)))

(define (shell% cmd)
  (let* ((port (open-input-pipe cmd))
         (result (get-string-all port)))
    (close-port port)
    result))

(define-syntax-rule (shell fmt args ...)
  (shell% (format #f fmt args ...)))

(define (package-profile pkg)
  (shell$
   "\
guix time-machine --channels=./tests/.channels.scm -- \
shell --pure --load-path=.guix ~a ~a:debug -- \
/bin/sh -c 'echo $GUIX_ENVIRONMENT'"
   pkg pkg))

(define (package-debug pkg)
  (string-append (package-profile pkg) "/lib/debug"))

(define (package-debuginfo pkg debuginfo)
  (shell$
   "\
guix time-machine --channels=./tests/.channels.scm -- \
shell --pure --load-path=.guix coreutils findutils -- \
/bin/sh -c 'find -L ~a -iname \"~a\" | head -1'"
   (package-debug pkg)
   debuginfo))

(define (package-symbols pkg debuginfo outfile)
  (shell
   "\
guix time-machine --channels=./tests/.channels.scm -- \
shell --pure --load-path=.guix coreutils elfutils:bin gawk -- \
/bin/sh -c 'eu-nm --format=sysv ~a | \
awk --field-separator=\"|\" --file=./tools/filter-symbols.awk | \
sort | uniq > ~a\
'"
   (package-debuginfo pkg debuginfo)
   outfile))

(define* (ftrace name
                 #:key
                 (pkg name)
                 (command pkg)
                 (debuginfo (string-append name ".debug"))
                 (symbol-of (basename (package-debuginfo pkg debuginfo) ".debug")))

  (define symbols-file #f)

  (setenv "FTRACE_DEBUG_PATH" (package-debug pkg))
  (setenv "FTRACE_SYMBOL_OF" symbol-of)
  (setenv "FTRACE_OUT" (string-append "./tests/test-ftrace-" name ".log"))

  (dynamic-wind
    (lambda ()
      (set! symbols-file (mkstemp
                          (string-append
                           "/tmp/libpatch-test-ftrace-" name "-XXXXXX")))
      (chmod symbols-file (logand #o660 (lognot (umask))))
      (package-symbols pkg debuginfo (port-filename symbols-file))
      (setenv "FTRACE_SYMBOLS" (port-filename symbols-file)))
    (lambda ()
      (with-output-to-file (string-append "./tests/test-ftrace-" name ".out")
        (lambda ()
          (apply
           system*
           "guix"
           "time-machine"
           "--channels=./tests/.channels.scm"
           "--"
           "shell"
           "--pure"
           "--preserve=FTRACE"
           "--load-path=.guix"
           "coreutils"
           "guile"
           pkg
           (string-append pkg ":debug")
           "--"
           "./tools/ftrace"
           command))))
    (lambda ()
      (delete-file (port-filename symbols-file))
      (close-port symbols-file))))

(unless (and=> (getenv "LIBPATCH_TEST_FTRACE") (cut string=? "1" <>))
  (test-skip "ftrace"))

(test-group "ftrace"

  (define-syntax-rule (test-ftrace name rest ...)
    (test-eq name
      0 (ftrace name rest ...)))

  (test-ftrace "gcc"
               #:command '("gcc" "--help"))

  (test-ftrace "make"
               #:command '("make" "--always-make" "--dry-run"))

  (test-ftrace "git"
               #:pkg "git-wf"
               #:command '("git" "status"))

  (test-ftrace "guile"
               #:pkg "guile"
               #:debuginfo "libguile-3.0.so*.debug"
               #:command '("guile" "--no-auto-compile" "-c"
                           "(map 1+ (iota 1000000)) (display \"finish\") (newline)"))

  ;; These coreutils commands do not require stdin.
  (test-group "coreutils"
    (for-each
     (lambda (cmd)
       (if (list? cmd)
           (test-ftrace (car cmd)
                        #:pkg "coreutils"
                        #:debuginfo (string-append (car cmd) ".debug")
                        #:command cmd)
           (test-ftrace cmd
                        #:pkg "coreutils"
                        #:debuginfo (string-append cmd ".debug")
                        #:command (list cmd))))
     '("date"
       "df"
       "dir"
       "env"
       "groups"
       "hostid"
       "id"
       "logname"
       "ls"
       "nproc"
       "printenv"
       ("stty" "--all")
       "sync"
       "tty"
       ("uname" "--all")
       "users"
       "vdir"
       "who"
       "whoami"))))
