(define-module (tests test-ftrace)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64))

(define (&command-error! cmd)
  (raise-exception
   (make-exception
    (make-external-error)
    (make-exception-with-irritants cmd)
    (make-exception-with-message
     "Command failed"))))

(define (shell$% cmd)
  (let* ((pipe (open-input-pipe cmd))
         (result (get-line pipe)))
    (unless (and=> (status:exit-val (close-pipe pipe))
                   (cut = EXIT_SUCCESS <>))
      (&command-error! cmd))
    result))

(define-syntax-rule (shell$ fmt args ...)
  (shell$% (format #f fmt args ...)))

(define (shell% cmd)
  (let* ((pipe (open-input-pipe cmd))
         (result (get-string-all pipe)))
    (unless (and=> (status:exit-val (close-pipe pipe))
                   (cut = EXIT_SUCCESS <>))
      (&command-error! cmd))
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

(define filter-awk-program
  "strtonum(\"0x\" $5) > 0 && $7 == \".text\" && $1 !~ /(\\.(part|isra|cold|hot|constprop)|_start)/ {
    gsub(/ /, \"\", $1);
    addresses[$2] = $1;
    symbols[$1] = $2;
}

END {
    for (addr in addresses) {
        sym = addresses[addr]
        if (addr == symbols[sym]) {
            print sym
        }
    }
}
")

(define (package-symbols debuginfo outfile)
  (let ((commands `(("eu-nm" "--format=sysv"
                     ,(package-debuginfo debuginfo))
                    ("awk" "--field-separator=|" ,filter-awk-program)
                    ("sort")
                    ("uniq")
                    ("tee" ,outfile)))
        (success? (lambda (pid)
                    (and=> (status:exit-val (cdr (waitpid pid)))
                           (cut = EXIT_SUCCESS <>)))))
    (call-with-values
        (lambda () (pipeline commands))
      (lambda (from to pids)
        (close to)
        (let ((symbols (get-string-all from)))
          (close from)
          (cond
           ((list-index (negate success?) (reverse pids)) =>
            (lambda (failed-at)
              (&command-error! (list-ref commands failed-at))))
           ((string-null? symbols)
            (raise-exception
             (make-exception
              (make-external-error)
              (make-exception-with-message
               "No symbol for package"))))
           (else
            symbols)))))))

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

