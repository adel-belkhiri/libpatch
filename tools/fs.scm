(define-module (tools fs)
  #:use-module (ice-9 control)
  #:use-module (ice-9 exceptions)
  #:use-module (srfi srfi-26)
  #:use-module (system base target)
  #:export (find-binary
            find-library))

(define (make-fhs-libs triplet prefix)
  (list
   (string-append prefix "/" triplet)
   prefix
   (string-append prefix "32")
   (string-append prefix "64")))

(define (fhs-libs)
  (let ((triplet (string-append (target-cpu) "-" (target-os))))
    (append
     (make-fhs-libs triplet "/lib")
     (make-fhs-libs triplet "/usr/lib")
     (make-fhs-libs triplet "/usr/local/lib"))))

(define (find-binary name)
  (let ((paths (string-split (getenv "PATH") #\:)))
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
         "Could not find binary in PATH"))))))

(define* (find-library name #:key (target (target-type)))
  (let ((libs (append
               (or (and=> (getenv "LIBRARY_PATH")
                          (cut string-split <> #\:))
                   '())
               (with-target target
                 (lambda ()
                   (fhs-libs))))))
    (let/ec return
      (for-each (lambda (path)
                  (let ((try (string-append path "/" name)))
                    (and=>
                     (false-if-exception
                      (canonicalize-path try))
                     return)))
                libs)
      (raise-exception
       (make-exception
        (make-external-error)
        (make-exception-with-irritants name)
        (make-exception-with-message
         "Could not find library"))))))
