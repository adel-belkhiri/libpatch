(define-module (project utils glob)
  #:use-module (srfi srfi-26)
  #:export (compile-glob-pattern
            match-glob))

;;; Commentary:
;;;
;;; Simple glob pattern matching.
;;;
;;; `compile-glob-pattern' can be used to compile a pattern.  The resulting
;;; procedure takes a single argument and returns #t if it matched the pattern,
;;; otherwise #f.
;;;
;;; `match-glob' can be used to match a string to multiple pattern, hiding away
;;; the details of the compilation.
;;;
;;; Code:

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

;;; Example:
;;;
;;;  (match-glob path
;;;    (("*.c" "*.h") (handle-c-file path))
;;;    (("*.cc" "*.hpp") (handle-c++-file path))
;;;    (else (handle-unknown-file path)))
(define-syntax match-glob
  (syntax-rules (else)
    ((_ string ((pattern ...) expr expr* ...) ... (else eexpr eexpr* ...))
     (cond
      ((or ((compile-glob-pattern pattern) string) ...) expr expr* ...) ...
      (else eexpr eexpr* ...)))))
