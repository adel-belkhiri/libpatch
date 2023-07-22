(define-module (tests test-init)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(define* (test-init #:optional (options '()))
  (eval-in-subprocess
   (patch:init
    (lambda ()
      (patch:dump
       (const #t)
       (lambda (errors)
         (patch:print-errors "dump" errors))
       '(global)
       (current-output-port)))
    (lambda (errors)
      (patch:print-errors "init" errors)
      #f)
    options)))

(test-begin "patch_init" 5)

(test-assert "Default initialization"
  (test-init))

(test-assert "Initialization with hashmap pow2 size"
  (test-init '((hashmap-pow2 . 1))))

(test-assert "Initialization with W^X enabled"
  (test-init '((enable-wxe? . #t))))

(test-assert "Initialization with debuginfo paths"
  (test-init '((debuginfo-paths . "not-a-real-path"))))

(test-assert "Initialize twice"
  (eval-in-subprocess
   (patch:init
    (lambda ()
      (patch:init
       (const #f)
       (match-lambda
         ((error)
          (if (= (patch:error-code error) ffi:PATCH_NOP)
              #t
              (begin
                (patch:print-errors "init" (list error))
                #f))))))
    (lambda (errors)
      (patch:print-errors "first-init" errors)
      #f))))

(test-end "patch_init")
