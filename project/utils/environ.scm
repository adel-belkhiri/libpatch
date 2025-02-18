(define-module (project utils environ)
  #:export (prepend-environ-path
            append-environ-path
            make-environ-path
            split-environ))

;;; Commentary:
;;;
;;; This module does not mutate `environ' directly.  Instead, it provides
;;; utilities for building environment variables that have a list of paths as a
;;; value.
;;;
;;; The module does however reads from `environ'.
;;;
;;; Code:

;;; Given a environment variable NAME=VALUE, returns a list of two elements
;;; (list NAME VALUE).  This also work with VALUE containing `=' in them.
(define (split-environ env)
  (let lp ((k 0))
    (if (char=? (string-ref env k) #\=)
        (list (string-take env k)
              (string-drop env (1+ k)))
        (lp (1+ k)))))

(define (format-environ-values . vals)
  (string-join vals ":" 'infix))

;;; Prepend VALS to NAME in environ.  This does not mutate the environment.
(define (prepend-environ-path name . vals)
  (string-append name "="
                 (let ((old (getenv name)))
                   (if old
                       (string-append (apply format-environ-values vals) ":" old)
                       (apply format-environ-values vals)))))

;;; Same as preprend-environ-path, but append to VALS to NAME instead.
(define (append-environ-path name . vals)
  (apply make-environ-path name
         (let ((old (getenv name)))
           (if old
               (cons old vals)
               vals))))

;;; Format a valid environment variable of the form: NAME=[VALS0[...:VALSN]]
(define (make-environ-path name . vals)
  (string-append name "=" (apply format-environ-values vals)))
