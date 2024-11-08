(define-module (project file-system search)
  #:use-module (ice-9 control)
  #:use-module (ice-9 exceptions)
  #:use-module (project progress)
  #:use-module (project utils colors)
  #:use-module (srfi srfi-26)
  #:use-module (system base target)
  #:export (find-binary
            find-binary/progress
            find-header
            find-library
            find-guile-module))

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

(define* (find-library name #:key required?)
  (let ((libs (append
               (or (and=> (getenv "LIBRARY_PATH")
                          (cut string-split <> #\:))
                   '())
               (fhs-libs))))
    (let ((library
              (let/ec return
                (for-each (lambda (path)
                            (let ((try (string-append path "/" name)))
                              (and=>
                               (false-if-exception
                                (canonicalize-path try))
                               return)))
                          libs)
                #f)))
      (when (and required? (not library))
        (raise-exception
         (make-exception
          (make-external-error)
          (make-exception-with-irritants name)
          (make-exception-with-message
           "Could not find required library."))))
      library)))

(define* (find-header name #:key required?)
  (let ((paths (append
                (list "/usr/include")
                (or
                 (and=> (getenv "C_INCLUDE_PATH")
                        (cut string-split <> #\:))
                 '())
                (or
                 (and=> (getenv "CPLUS_INCLUDE_PATH")
                        (cut string-split <> #\:))
                 '()))))
    (let ((header
           (let/ec return
             (for-each (lambda (path)
                         (let ((try (string-append path "/" name)))
                           (and=> (false-if-exception
                                   (canonicalize-path try))
                                  return)))
                       paths)
             #f)))
      (when (and required? (not header))
        (raise-exception
         (make-exception
          (make-external-error)
          (make-exception-with-irritants name)
          (make-exception-with-message
           "Could not find required header."))))
      header)))

(define* (find-binary name #:key required?)
  (let ((paths (string-split (getenv "PATH") #\:)))
    (let ((binary
           (let/ec return
             (for-each (lambda (path)
                         (let ((try (string-append path "/" name)))
                           (and=>
                            (false-if-exception (canonicalize-path try))
                            return)))
                       paths)
             #f)))
      (when (and required? (not binary))
        (raise-exception
         (make-exception
          (make-external-error)
          (make-exception-with-irritants name)
          (make-exception-with-message
           "Could not find required binary."))))
      binary)))

(define (find-binary/progress name . rest)
  (with-nest-progress
   ("looking for ~a" name)
   (let ((found (apply find-binary name rest)))
     (if found
         (progress "~a ~a -> ~a"
                   (colorize-string "OK" %found-color)
                   name
                   (colorize-string found %file-color))
         (progress "~a ~a"
                   (colorize-string "NO" %missing-color)
                   name))
     found)))

(define (%find-guile-module module)
  (let ((suffix (module-filename module)))
    (let/ec return
      (for-each
       (lambda (path)
         (and=>
          (false-if-exception
           (canonicalize-path
            (string-append path "/" suffix)))
          return))
       %load-path)
      #f)))

(define* (find-guile-module module #:key required?)
  (let ((path (and=> (resolve-module module) %find-guile-module)))
    (when (and required? (not path))
      (raise-exception
       (make-exception
        (make-external-error)
        (make-exception-with-irritants module)
        (make-exception-with-message
         "Could not find required module."))))
    path))
