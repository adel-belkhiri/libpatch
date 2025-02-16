(define-module (project file-system)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 match)
  #:export (mkdir-p))

(define not-separator
  (char-set-complement
   (case (system-file-name-convention)
     ((posix) (char-set #\/))
     ((windows) (char-set #\/ #\\)))))

;; From Guix.
(define (mkdir-p dir)
  (canonicalize-path
   (let loop ((components (string-tokenize dir not-separator))
              (root (if (absolute-file-name? dir) "" ".")))
     (match components
       (() root)
       (("." . rest)
        (loop rest root))
       ((head . tail)
        (let ((new-root (string-append root "/" head)))
          (with-exception-handler
              (lambda (exn)
                (unless (and (eq? (exception-kind exn) 'system-error)
                             (= EEXIST (car (list-ref (exception-args exn) 3))))
                  (raise-exception exn)))
            (lambda () (mkdir new-root))
            #:unwind? #t)
          (loop
           tail
           new-root)))))))
