(define-module (project utils pkg-config)
  #:use-module (project subprocess)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 match)
  #:use-module (ice-9 textual-ports)
  #:use-module (srfi srfi-26)
  #:export (modversion
            static
            libs
            libs-only-l
            libs-only-other
            libs-only-L
            cflags
            cflags-only-I
            cflags-only-other
            exists?))

;;; Commentary:
;;;
;;; Thin wrappers around `pkg-config'.
;;;
;;; FIXME: Parse .pc files in Guile instead.
;;;
;;; Code:

(define (pkg-config . args)
  (match (list (pipe) (pipe))
    (((out . output) (err . error))
     (dynamic-wind
       (const #t)
       (lambda ()
         (let ((status (popen
                        "pkg-config"
                        args
                        #:output output
                        #:error error)))
           (close output)
           (close error)
           (if (and=> (status:exit-val status)
                      (cut = EXIT_SUCCESS <>))
               (get-line out)
               (raise-exception
                (make-exception
                 (make-external-error)
                 (make-exception-with-irritants args)
                 (make-exception-with-message
                  (get-string-all err)))))))
       (lambda ()
         (close out)
         (close err)
         (close output)
         (close error))))))

(define (modversion package)
  (pkg-config "--modversion" package))

(define (static package)
  (pkg-config "--static" package))

(define (libs package)
  (pkg-config "--libs" package))

(define (libs-only-l package)
  (pkg-config "--libs-only-l" package))

(define (libs-only-other package)
  (pkg-config "--libs-only-other" package))

(define (libs-only-L package)
  (pkg-config "--libs-only-L" package))

(define (cflags package)
  (pkg-config "--cflags" package))

(define (cflags-only-I package)
  (pkg-config "--cflags-only-I" package))

(define (cflags-only-other package)
  (pkg-config "--cflags-only-other" package))

(define (exists? package)
  (and (false-if-exception
        (pkg-config "--exists" package))
       #t))
