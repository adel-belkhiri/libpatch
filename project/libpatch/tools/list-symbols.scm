(define-module (project libpatch tools list-symbols)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:export (list-symbols))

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

(define (get-lib-debug-paths)
  (filter file-exists?
          (or (and=>
               (getenv "LIBRARY_PATH")
               (lambda (paths)
                 (map (cut string-append <> "/debug")
                      (string-split paths #\:))))
              '())))

(define (debuginfod-find path)
  (with-error-to-file "/dev/null"
    (lambda ()
      (let* ((pipe (open-pipe* OPEN_READ "debuginfod-find" "debuginfo" path))
             (debuginfo-path (get-line pipe)))
        (close-pipe pipe)
        (if (eof-object? debuginfo-path) #f debuginfo-path)))))

(define (debuginfod-find/fallback path)
  (let ((commands `(("find" "-L" ,@(get-lib-debug-paths)
                     "-wholename" ,(string-append "*" path ".debug"))
                    ("head" "-1"))))
    (call-with-values
        (lambda () (pipeline commands))
      (lambda (from to pids)
        (close to)
        (let ((debuginfo-path (get-line from)))
          (close from)
          (if (eof-object? debuginfo-path)
              #f
              debuginfo-path))))))

(define (list-symbols% path)
  (let ((commands `(("eu-nm" "--format=sysv" ,path)
                    ("awk" "--field-separator=|" ,filter-awk-program)
                    ("sort")
                    ("uniq")))
        (success? (lambda (pid)
                    (and=> (status:exit-val (cdr (waitpid pid)))
                           (cut = EXIT_SUCCESS <>)))))
    (call-with-values
        (lambda () (pipeline commands))
      (lambda (from to pids)
        (close to)
        (let ((symbols (get-string-all from)))
          (cond
           ((list-index (negate success?) (reverse pids)) =>
            (lambda (failed-at)
              (raise-exception
               (make-exception
                (make-external-error)
                (make-exception-with-irritants
                 (list-ref commands failed-at))
                (make-exception-with-message "Command failed")))))
           ((string-null? symbols)
            (raise-exception
             (make-exception
              (make-external-error)
              (make-exception-with-message
               "No symbol for package"))))
           (else
            (display symbols))))))))


(define (list-symbols path)
  (let ((path (or (debuginfod-find path)
                  (debuginfod-find/fallback (canonicalize-path path)))))
    (if path
        (list-symbols% path)
        (raise-exception
         (make-exception
          (make-external-error)
          (make-exception-with-irritants path)
          (make-exception-with-message
           "Can not find file with symbols"))))))
