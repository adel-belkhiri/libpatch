(define-module (project configure guess)
  #:use-module (ice-9 exceptions)
  #:use-module (project file-system search)
  #:use-module (project progress)
  #:use-module (project utils colors)
  #:use-module (system base target)
  #:export (guess-arch
            guess-build
            guess-srcdir
            guess-c-toolchain
            guess-c++-toolchain))

(define (guess-srcdir unique-file)
  (with-nest-progress
   ("guessing source directory with unique file ~a"
    (colorize-string unique-file %file-color))
   (let ((try-guess
          (lambda (guess)
            (let ((found? (file-exists?
                           (string-append guess "/" unique-file))))
              (progress "~a ~a"
                        (if found?
                            (colorize-string "OK" %found-color)
                            (colorize-string "NO" %missing-color))
                        (colorize-string guess %file-color))
              (and found? guess)))))
     (or (and=> (false-if-exception (canonicalize-path ".")) try-guess)
         (and=> (false-if-exception (canonicalize-path "..")) try-guess)
         (raise-exception
          (make-exception
           (make-external-error)
           (make-exception-with-message
            "Could not guess source directory.  Please provide --srcdir.")))))))

(define guess-arch target-cpu)

(define guess-build target-type)

(define (auto-detect-toolchain% guess)
  (let ((found (or (find-binary (string-append (target-type) "-" guess))
                   (find-binary guess))))
    (if found
        (progress "~a ~a -> ~a"
                  (colorize-string "OK" %found-color)
                  guess
                  (colorize-string found %file-color))
        (progress "~a ~a"
                  (colorize-string "NO" %missing-color)
                  guess
                  found))
    found))

(define (guess-c-toolchain)
  (with-nest-progress
   "guessing C toolchain"
   (or
    (auto-detect-toolchain% "gcc")
    (auto-detect-toolchain% "clang")
    (auto-detect-toolchain% "cc")
    (raise-exception
     (make-exception
      (make-external-error)
      (make-exception-with-message
       "Could not detect a valid C toolchain"))))))

(define* (guess-c++-toolchain #:key required?)
  (with-nest-progress
   "guessing C++ toolchain"
   (or
    (auto-detect-toolchain% "g++")
    (auto-detect-toolchain% "clang++")
    (auto-detect-toolchain% "c++")
    (if required?
        (raise-exception
         (make-exception
          (make-external-error)
          (make-exception-with-message
           "Could not detect a valid C++ toolchain")))
        #f))))
