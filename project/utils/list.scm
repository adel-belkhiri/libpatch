(define-module (project utils list)
  #:export (cond-list
            flatten))

;;; Commentary:
;;;
;;; Simple list utilities.
;;;
;;; Code:

;;; Append extra elements to BASE-LIST depending on conditions.
;;;
;;; Example:
;;;
;;;  (cond-list
;;;      '(1 2 3)
;;;    ((number? 4)
;;;     4 5 6)
;;;     ((number? "4")
;;;      "4" "5" "6"))
;;;
;;;   => (1 2 3 4 5 6)
;;;
(define-syntax-rule (cond-list base-list (condition extra-elements ...) ...)
  (append
   base-list
   (if condition
       (list extra-elements ...)
       '()) ...))

(define (%flatten lst new-lst)
  (if (null? lst)
      new-lst
      (let ((elem (car lst)))
        (%flatten (cdr lst)
                  (cond
                   ((null? elem) new-lst)
                   ((pair? elem) (%flatten elem new-lst))
                   (else (cons elem new-lst)))))))

;;; Flatten LIST.
;;;
;;; Example:
;;;
;;;   (flatten '(1 ((2) (((((3)))))))) => (1 2 3)
(define (flatten list)
  (reverse (%flatten list '())))
