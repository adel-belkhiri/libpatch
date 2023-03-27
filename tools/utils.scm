(define-module (tools utils)
  #:use-module (ice-9 control)
  #:use-module (ice-9 exceptions)
  #:export (find-binary))

(define find-binary
  (let ((paths (string-split (getenv "PATH") #\:)))
    (lambda (name)
      (let/ec return
        (for-each (lambda (path)
                    (let ((try (string-append path "/" name)))
                      (when (file-exists? try)
                        (return try))))
                  paths)
        (raise-exception
         (make-exception
          (make-external-error)
          (make-exception-with-irritants name)
          (make-exception-with-message
           "Could not find binary in PATH")))))))
