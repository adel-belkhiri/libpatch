(define-module (tests test-ftrace)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:use-module (tools packages))

;; These coreutils commands do not require stdin.
(define coreutils-binaries
  '("date"
    "df"
    "dir"
    "env"
    "hostid"
    "id"
    "ls"
    "nproc"
    "printenv"
    "sync"
    ("uname" "--all")
    "users"
    "vdir"
    "who"
    "whoami"))

(define* (ftrace name
                 #:key
                 (command name)
                 (debuginfo (string-append name ".debug"))
                 (symbol-of (basename (package-debuginfo debuginfo) ".debug")))

  (define symbols-file #f)

  (setenv "FTRACE_SYMBOL_OF" symbol-of)
  (setenv "FTRACE_OUT" (string-append "./tests/test-ftrace-" name ".log"))

  (dynamic-wind
    (lambda ()
      (set! symbols-file (mkstemp
                          (string-append
                           "/tmp/libpatch-test-ftrace-" name "-XXXXXX")))
      (chmod symbols-file (logand #o660 (lognot (umask))))
      (package-symbols debuginfo (port-filename symbols-file))
      (setenv "FTRACE_SYMBOLS" (port-filename symbols-file)))
    (lambda ()
      (with-output-to-file (string-append "./tests/test-ftrace-" name ".out")
        (lambda ()
          (apply system* "ftrace" command))))
    (lambda ()
      (delete-file (port-filename symbols-file))
      (close-port symbols-file))))

(when (getenv "LIBPATCH_SKIP_INTEGRATION_TESTS")
  (test-skip "ftrace"))
(test-begin "ftrace" (+ 2 (length coreutils-binaries)))

(define-syntax-rule (test-ftrace name rest ...)
  (test-eq name
    0 (ftrace name rest ...)))

(test-ftrace "make"
             #:command '("make" "--always-make" "--dry-run"))

(test-ftrace "guile"
             #:debuginfo "libguile-3.0.so*.debug"
             #:command '("guile" "--no-auto-compile" "-c"
                         "(map 1+ (iota 1000000)) (display \"finish\") (newline)"))

(test-begin "coreutils" (length coreutils-binaries))

(for-each
 (lambda (cmd)
   (if (list? cmd)
       (test-ftrace (car cmd)
                    #:debuginfo (string-append (car cmd) ".debug")
                    #:command cmd)
       (test-ftrace cmd
                    #:debuginfo (string-append cmd ".debug")
                    #:command (list cmd))))
 coreutils-binaries)

(test-end "coreutils")

(test-end "ftrace")
