(define-module (project configure guess)
  #:use-module (ice-9 exceptions)
  #:use-module (project configure progress)
  #:use-module (project configure find)
  #:use-module (project utils colors)
  #:use-module (srfi srfi-1)
  #:use-module (system base target)
  #:export (guess-arch
            guess-build
            guess-srcdir
            guess-c-toolchain
            guess-c++-toolchain))

;;; Commentary:
;;;
;;; Helpers to guess stuff about the system and the project.
;;;
;;; Code:

;;; Guess where the source directory of the project is using UNIQUE-FILE.
;;;
;;; The check is made only on "." and ".." and match if and only if UNIQUE-FILE
;;; exists.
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

;;; Guess the architecture based on the current target CPU.
(define guess-arch target-cpu)

;;; Guess the build target based on the current target type.
(define guess-build target-type)

;;; Try to find GUESS.  First by trying with the target type, then by using the
;;; name only.
(define (auto-detect-toolchain% guess)
  (or (find-binary (string-append (target-type) "-" guess))
      (find-binary guess)))

;;; Guess the C toolchain to be used.
;;;
;;; The lookup are made in this order by default:
;;;
;;;  - gcc
;;;  - clang
;;;  - cc
(define* (guess-c-toolchain #:key
                            required?
                            (guesses '("gcc" "clang" "cc")))
  (with-nest-progress
      "guessing C toolchain"
      (or
       (find auto-detect-toolchain% guesses)
       (if required?
           (raise-exception
            (make-exception
             (make-external-error)
             (make-exception-with-message
              "Could not detect a valid C toolchain")))
           #f))))

;;; Guess the C toolchain to be used.
;;;
;;; The lookup are made in this order by default:
;;;
;;;  - g++
;;;  - clang++
;;;  - c++
(define* (guess-c++-toolchain #:key
                              required?
                              (guesses '("g++" "clang++" "c++")))
  (with-nest-progress
      "guessing C++ toolchain"
      (or
       (find auto-detect-toolchain% guesses)
       (if required?
           (raise-exception
            (make-exception
             (make-external-error)
             (make-exception-with-message
              "Could not detect a valid C++ toolchain")))
           #f))))
