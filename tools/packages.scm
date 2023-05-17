(define-module (tools packages)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:export (package-symbols
            package-debuginfo
            get-lib-debug-paths))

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
