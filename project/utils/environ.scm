(define-module (project utils environ)
  #:export (prepend-environ-path
            append-environ-path
            make-environ-path
            split-environ))

(define (split-environ env)
  (let lp ((k 0))
    (if (char=? (string-ref env k) #\=)
        (list (string-take env k)
              (string-drop env (1+ k)))
        (lp (1+ k)))))

(define (format-environ-values . vals)
  (string-join vals ":" 'infix))

(define (prepend-environ-path name . vals)
  (string-append name "="
                 (let ((old (getenv name)))
                   (if old
                       (string-append (apply format-environ-values vals) ":" old)
                       (apply format-environ-values vals)))))

(define (append-environ-path name . vals)
  (apply make-environ-path name
         (let ((old (getenv name)))
           (if old
               (cons old vals)
               vals))))

(define (make-environ-path name . vals)
  (string-append name "=" (apply format-environ-values vals)))
