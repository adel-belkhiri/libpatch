(define-module (tests test-ftrace)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:use-module (project file-system search)
  #:use-module (project libpatch tools invoke)
  #:use-module (project libpatch tools list-symbols))

(define* (ftrace name path
                 #:key
                 (command name)
                 (symbol-of name))

  (define symbols-file #f)

  (setenv "FTRACE_SYMBOL_OF" symbol-of)
  (setenv "FTRACE_OUT" (string-append "./tests/test-ftrace-" name ".log"))

  (dynamic-wind
    (lambda ()
      (set! symbols-file (mkstemp
                          (string-append
                           "/tmp/libpatch-test-ftrace-" name "-XXXXXX")))
      (chmod symbols-file (logand #o660 (lognot (umask))))
      (parameterize ((current-output-port symbols-file))
        (list-symbols path))
      (seek symbols-file 0 SEEK_SET)
      (setenv "FTRACE_SYMBOLS" (port-filename symbols-file)))
    (lambda ()
      (with-output-to-file (string-append "./tests/test-ftrace-" name ".out")
        (lambda ()
          (success-value
           (system (format #f "patch-ftrace ~{'~a' ~}" command))))))
    (lambda ()
      (delete-file (port-filename symbols-file))
      (close-port symbols-file))))

(let ((test-count 17))
  (unless conf:build-libpatch-ftrace
    (test-skip test-count))
  (test-begin "ftrace" test-count))

(define-syntax-rule (test-ftrace name rest ...)
  (test-eq name
    0 (ftrace name rest ...)))

(test-ftrace "make" (find-binary "make")
             #:command '("make" "--always-make" "--dry-run"))

(let ((program ''(begin
                  (let ((n 10000000))
                    (unless (= (/ (* n (1+ n)) 2)
                               (let lp ((k 0) (sum 0))
                                 (if (> k n) sum (lp (1+ k) (+ k sum)))))
                      (throw 'error))))))
  (test-ftrace "guile" (find-library "libguile-3.0.so")
               #:symbol-of "libguile*"
               #:command `(,(basename conf:GUILE_BIN) "--no-auto-compile" "-c"
                           ,(format #f "(~{~a ~})" program))))

(test-begin "coreutils" 15)

(define-syntax-rule (test-coreutils command args ...)
  (test-ftrace command (find-binary command)
               #:command (list command args ...)))

(test-coreutils "date")
(test-coreutils "df")
(test-coreutils "dir")
(test-coreutils "env")
(test-coreutils "hostid")
(test-coreutils "id")
(test-coreutils "ls")
(test-coreutils "nproc")
(test-coreutils "printenv")
(test-coreutils "sync")
(test-coreutils "uname" "--all")
(test-coreutils "users")
(test-coreutils "vdir")
(test-coreutils "who")
(test-coreutils "whoami")

(test-end "coreutils")

(test-end "ftrace")
