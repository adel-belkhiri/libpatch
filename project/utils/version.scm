(define-module (project utils version)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:export (string-version>=?
            string-version<?))

;;; Commentary:
;;;
;;; Semantic version comparisons.
;;;
;;; This uses the C library `strverscmp' function and thus requires foreign
;;; interface to it.
;;;
;;; Code:

(define strverscmp
  (let ((%strverscmp (foreign-library-function #f "strverscmp"
                                               #:return-type int
                                               #:arg-types (list '* '*)
                                               #:return-errno? #f)))
    (lambda (s1 s2)
      (%strverscmp (string->pointer s1)
                   (string->pointer s2)))))


(define (string-version<? s1 s2)
  (let ((result (strverscmp s1 s2)))
    (< result 0)))

(define (string-version>=? s1 s2)
  (let ((result (strverscmp s1 s2)))
    (>= result 0)))
