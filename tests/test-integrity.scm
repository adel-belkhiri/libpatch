(define-module (tests test-integrity)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 format)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (project file-system)
  #:use-module (project libpatch tools invoke)
  #:use-module (project libpatch tools list-symbols)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64))

(define* (integrity path #:optional (args '()) #:key module)
  (success-value
   (system (format #f
                   "patch-integrity ~@['--module=~a' ~]~a ~{'~a' ~}"
                   module
                   path args))))

(let ((test-count 17))
  (unless conf:build-libpatch-integrity
    (test-skip test-count))
  (test-begin "integrity" test-count))

(define-syntax-rule (test-integrity name rest ...)
  (test-equal name
    EXIT_SUCCESS (integrity name rest ...)))

(define-syntax-rule (test-glibc name args ...)
  (test-integrity name args ...
                  #:module "libc.so*"))

(test-integrity "make" '("--always-make" "--dry-run"))


(let ((program '(begin
                  (let ((n 10000000))
                    (unless (= (/ (* n (1+ n)) 2)
                               (let lp ((k 0) (sum 0))
                                 (if (> k n) sum (lp (1+ k) (+ k sum)))))
                      (throw 'error))))))
  (test-integrity (basename conf:GUILE_BIN) `("--no-auto-compile" "-c"
                                      ,(format #f "(~{~a ~})" program))
                  #:module "libguile*"))

(test-begin "coreutils" 15)

(test-glibc "date")
(test-glibc "df")
(test-glibc "dir")
(test-glibc "env")
(test-glibc "hostid")
(test-glibc "id")
(test-glibc "ls")
(test-glibc "nproc")
(test-glibc "printenv")
(test-glibc "sync")
(test-glibc "uname" '("--all"))
(test-glibc "users")
(test-glibc "vdir")
(test-glibc "who")
(test-glibc "whoami")

(test-end "coreutils")

(test-end "integrity")
