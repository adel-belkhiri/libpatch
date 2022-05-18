;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

(define-module (libpatch module)
  #:use-module (ice-9 string-fun)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:export (load-module
            module-function))

(define (load-module% name)
  (load-foreign-library name #:global? #t #:lazy? #t))

(define* (load-module name #:optional (init #f))
  (let ([lib (load-module% name)])
    (when init
      (let ([fn (module-function% lib init)])
        (fn)))
    lib))

(define* (module-function% lib fn-name
                           #:key
                           (return-type void)
                           (arg-types '())
                           (return-errno? #f))
  (pointer->procedure return-type
                      (foreign-library-pointer lib fn-name)
                      arg-types
                      #:return-errno? return-errno?))

(define (module-function lib . args)
  (apply module-function%
         (cons (if (foreign-library? lib) lib (load-module% lib))
               args)))
