(define-module (project configure config-file c)
  #:use-module (ice-9 match)
  #:use-module (oop goops)
  #:use-module (project configure config-file)
  #:use-module (project package)
  #:use-module (project package c)
  #:use-module (project oop)
  #:export (<c-config-file>
            c-config-file
            c-config-file?))

;;; Commentary:
;;;
;;; A C config file export the configuration for C toolchains using the
;;; pre-processor.
;;;
;;; A C config file will only export the following:
;;;
;;;  - booleans
;;;  - numbers
;;;  - strings
;;;
;;; all other types will be exported as a quoted string.
;;;
;;; A C config file will rename exported variable by making them all upper case
;;; and replacing none-alphabetic/numeric characters with a `_' character.
;;;
;;; A C config file will add the namespace as a prefix to the definitions
;;; generated.
;;;
;;; Code:

(define-project-class <c-config-file> (<config-file>))

(define format-value/c
  (match-lambda
    ((? boolean? value) "")
    ((? number? value) value)
    (value (format #f "\"~a\"" value))))

(define (name->c-name string)
  "Normalize STRING so that it's valid in C and capitalized."
  (string-map
   (lambda (c)
     (cond
      ((char-alphabetic? c)
       (char-upcase c))
      ((char-numeric? c)
       c)
      (else #\_)))
   string))

(define-method (variable=>config-file (conf <c-config-file>)
                                      (name <string>)
                                      (value <top>)
                                      (port <port>))
  (let ((c-name (name->c-name name)))
    (if (not value)
        (format port "/* #undef ~a~a */\n"
                (config-file-namespace conf)
                c-name)
        (format port "#define ~a~a ~a\n"
                (config-file-namespace conf)
                c-name
                (format-value/c value)))))
