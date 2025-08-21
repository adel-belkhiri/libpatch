(define-module (project file-system temp)
  #:export (
            with-temporary-file
            ))

(define* (with-temporary-file proc #:optional (mode "w+"))
  (let* ((port (mkstemp "/tmp/libpatch-temporary-XXXXXX" mode))
         (path (port-filename port)))
    (dynamic-wind
      (const #t)
      (lambda ()
        (proc port))
      (lambda ()
        (false-if-exception
         (delete-file path))
        (close-port port)))))
