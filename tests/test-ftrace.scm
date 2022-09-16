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

(define (get-lib-debug-paths)
  (filter file-exists?
          (or (and=> (getenv "LIBRARY_PATH")
                     (lambda (paths)
                       (map (cut string-append <> "/debug")
                            (string-split paths #\:))))
              '())))

(define (package-debuginfo debuginfo)
  (shell$
   "find -L ~{~a ~}-iname \"~a\" | head -1"
   (get-lib-debug-paths)
   debuginfo))

(define (package-symbols debuginfo outfile)
  (shell
   "\
eu-nm --format=sysv ~a | \
awk --field-separator=\"|\" --file=./scripts/filter-symbols.awk | \
sort | uniq | tee ~a"
   (package-debuginfo debuginfo)
   outfile))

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
          (apply system* "./scripts/ftrace" command))))
    (lambda ()
      (delete-file (port-filename symbols-file))
      (close-port symbols-file))))


(when (getenv "LIBPATCH_SKIP_INTEGRATION_TESTS")
  (test-skip "ftrace"))
(test-group "ftrace"

  (define-syntax-rule (test-ftrace name rest ...)
    (test-eq name
      0 (ftrace name rest ...)))

  (test-ftrace "make"
               #:command '("make" "--always-make" "--dry-run"))

  (test-ftrace "guile"
               #:debuginfo "libguile-3.0.so*.debug"
               #:command '("guile" "--no-auto-compile" "-c"
                           "(map 1+ (iota 1000000)) (display \"finish\") (newline)"))

  ;; These coreutils commands do not require stdin.
  (test-group "coreutils"
    (for-each
     (lambda (cmd)
       (if (list? cmd)
           (test-ftrace (car cmd)
                        #:debuginfo (string-append (car cmd) ".debug")
                        #:command cmd)
           (test-ftrace cmd
                        #:debuginfo (string-append cmd ".debug")
                        #:command (list cmd))))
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
       "whoami"))))

