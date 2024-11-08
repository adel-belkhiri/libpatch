;;; SPDX-License-Identifier: GPL-3.0-or-later
;;;
;;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

(define-module (project utils glob)
  #:use-module (srfi srfi-26)
  #:export (compile-glob-pattern
            match-glob))

(define (make-node match next)
  (lambda (string)
    (let ((rest (match string)))
      (if rest
          (next rest)
          #f))))

(define the-terminal-node
  (make-node
   string-null?
   (const #t)))

(define (chain . matches)
  (if (null? matches)
      the-terminal-node
      (make-node (car matches)
                 (apply chain (cdr matches)))))

(define (make-prefix-match prefix)
  (lambda (string)
    (let ((len (string-prefix-length prefix string)))
      (if (= 0 len)
          (if (string-null? prefix) string #f)
          (substring string len)))))

(define (make-contains-match suffix)
  (if (string-null? suffix)
      (const "")
      (lambda (string)
        (let ((k (string-contains string suffix)))
          (if k
              (substring string (+ k (string-length suffix)))
              #f)))))

(define compile-glob-pattern
  (let ((cache (make-hash-table)))
    (lambda (pattern)
      (or (hash-ref cache pattern)
          (hash-set! cache pattern
           (apply chain
                  (let ((lst (string-split pattern (cut char=? <> #\*))))
                    (cons
                     (make-prefix-match (car lst))
                     (map make-contains-match (cdr lst))))))))))

(define-syntax match-glob
  (syntax-rules (else)
    ((_ string ((pattern ...) expr expr* ...) ... (else eexpr eexpr* ...))
     (cond
      ((or ((compile-glob-pattern pattern) string) ...) expr expr* ...) ...
      (else eexpr eexpr* ...)))))
