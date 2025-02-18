(define-module (project build test-suite)
  #:use-module (ice-9 threads)
  #:use-module (oop goops)
  #:use-module (project build)
  #:use-module (project oop)
  #:export (<testable>
            <testable/serial>
            check
            current-testing-environment))

(define-project-class <testable> (<buildable>))

(define-project-class <testable/serial> (<testable>))

(define current-testing-environment
  (make-parameter '()))

(define-method (build (this <testable>))
  (check this (current-testing-environment)))

(define serial-mutex (make-mutex))

(define-method (build (this <testable/serial>))
  (with-mutex serial-mutex
    (next-method)))

(define-method (always-build? (this <testable>))
  #t)

(define-generic check)
