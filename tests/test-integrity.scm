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
  #:use-module (srfi srfi-9)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64))

(define coreutils-test-count 15)

(define csmith-test-count 15)

(define other-test-count 2)

(define total-test-count
  (+
   coreutils-test-count
   csmith-test-count
   other-test-count
   ))

(define current-exec-model-type
  (make-parameter #f))

(define* (integrity path #:optional (args '()) #:key module)
  (if conf:build-libpatch-integrity
      (success-value
       (system (format #f
                       "patch-integrity ~@['--module=~a' ~]~@['--exec-model-type=~a' ~]~a ~{'~a' ~}"
                       module
                       (current-exec-model-type)
                       path args)))
      'skip))

(define-syntax-rule (test-integrity name rest ...)
  (test-equal name
    EXIT_SUCCESS (integrity name rest ...)))

(define-syntax-rule (test-csmith seed)
  (system* "run-integrity-benchmark" (number->string seed)))


(define (run-coreutils-tests)
  (test-begin "coreutils" coreutils-test-count)
  (test-integrity "date")
  (test-integrity "df")
  (test-integrity "dir")
  (test-integrity "env")
  (test-integrity "hostid")
  (test-integrity "id")
  (test-integrity "ls")
  (test-integrity "nproc")
  (test-integrity "printenv")
  (test-integrity "sync")
  (test-integrity "uname" '("--all"))
  (test-integrity "users")
  (test-integrity "vdir")
  (test-integrity "who")
  (test-integrity "whoami")
  (test-end "coreutils"))

(define (run-csmith-tests)

  (define-record-type <program>
    (make-program seed path)
    program?
    (seed program-seed)
    (path program-path))

  (define includedir
    (if conf:csmith
        (string-append "-I" conf:csmith-include-directory)
        #f))

  (define (make-tmpfile)
    (mkstemp "/tmp/libpatch-integrity-tests-XXXXXX"))

  (define (make-random-program seed)
    (let* ((dst-file (make-tmpfile))
           (dst-file-name (port-filename dst-file)))
      (close dst-file)
      (call-with-values
          (lambda ()
            (with-error-to-file "/dev/null"
              (lambda ()
                (pipeline `((,conf:csmith "--seed" ,(number->string seed))
                            (,conf:CC "-O0" "-g",includedir "-x" "c" "-o" ,dst-file-name "-"))))))
        (lambda (from to pids)
          (close from)
          (close to)
          (for-each waitpid pids)))
      (make-program seed dst-file-name)))

  (define (run-program . args)
    ;; We put a timeout of 2 seconds on the execution because programs generated
    ;; by Csmith can have infinite loops.
    (pk args)
    (let* ((pipe (apply open-pipe* OPEN_READ "timeout" "2" args))
           (line (get-line pipe)))
      (let ((status (close-pipe pipe)))
        (values
         status
         (if (and=> (status:exit-val status) (cut = <> EXIT_SUCCESS))
             (string->number
              (string-drop line (1+ (string-rindex line #\space)))
              16)
             #f)))))

  (define (validate-random-program program checksum)
    (call-with-values
        (lambda ()
          (run-program "patch-integrity"
                       (format #f "~@[--exec-model-type=~a~]"
                               (current-exec-model-type))
                       (program-path program)))
      (lambda (status output)
        (cond
         ((and=> output (cut = <> checksum)) 'okay)
         ((and=> (status:exit-val status) (cut = <> 124)) 'timeout)
         (else
          (raise-exception
           (make-exception
            (make-exception-with-origin (program-seed program))
            (make-exception-with-irritants
             `((checksum . ,checksum)
               (result   . ,output)
               (status   . ,status)))
            (make-exception-with-message
             "checksums mismatch"))))))))

  (define (test-random-program program)
    (call-with-values
        (lambda () (run-program (program-path program)))
      (lambda (status output)
        (if output
            (with-exception-handler identity
              (lambda () (validate-random-program program output))
              #:unwind? #t)
            'skip))))

  (define (run-csmith-test seed)
    (cond
     ((and conf:csmith conf:build-libpatch-integrity)
      (let ((program (make-random-program seed)))
        (dynamic-wind
          (const #t)
          (lambda ()
            (test-random-program program))
          (lambda ()
            (delete-file (program-path program))))))
     (else
      'skip)))

  (test-begin "csmith" csmith-test-count)

  (unless (and conf:csmith conf:build-libpatch-integrity)
    (test-skip "csmith"))

  (let loop ((k 0))
    (unless (= k csmith-test-count)
      (let ((result (run-csmith-test k)))
        (when (eq? result 'skip)
          (test-skip 1))
        (test-eq k
          'okay result))
      (loop (1+ k))))

  (test-end "csmith"))

(define (run-other-tests)
  (test-integrity "make" '("--always-make" "--dry-run"))
  (test-integrity (basename conf:GUILE_BIN)
                  `("--no-auto-compile" "-c"
                    ,(format #f "~s"
                             '(begin
                                (let ((n 10000000))
                                  (unless (= (/ (* n (1+ n)) 2)
                                             (let lp ((k 0) (sum 0))
                                               (if (> k n) sum (lp (1+ k) (+ k sum)))))
                                    (throw 'error))))))
                  #:module "libguile*"))

(define (run-integrity-tests)
  (for-each
   (lambda (exec-model-type)
     (define suite-name (format #f "integrity ~a" exec-model-type))
     (test-begin suite-name total-test-count)
     (unless conf:build-libpatch-integrity
       (test-skip total-test-count))
     (parameterize ((current-exec-model-type exec-model-type))
       (run-coreutils-tests)
       (run-csmith-tests)
       (run-other-tests))
     (test-end suite-name))
   '("probe" "around" "return")))

(run-integrity-tests)
