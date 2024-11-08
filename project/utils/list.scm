(define-module (project utils list)
  #:export (cond-list
            flatten))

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

(define (flatten lst)
  (reverse (%flatten lst '())))
