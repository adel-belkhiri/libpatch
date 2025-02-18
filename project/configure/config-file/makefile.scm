(define-module (project configure config-file makefile)
  #:use-module (ice-9 match)
  #:use-module (oop goops)
  #:use-module (project configure config-file)
  #:use-module (project oop)
  #:export (<makefile-config-file>
            makefile-config-file
            makefile-config-file?))

;;; Commentary:
;;;
;;; A Makefile config file does not use the namespace.
;;;
;;; It exports variables as a serie of `key=value'.
;;;
;;; Boolean values are either `1' or empty.
;;;
;;; A <c-package> objet can be exported.
;;;
;;; Code:

(define-project-class <makefile-config-file> (<config-file>))

(define format-value/makefile
  (match-lambda
    ((? boolean? value)
     (if value "1" ""))
    ((? list? value)
     (format #f "~{ ~a~}"
             (map format-value/makefile value)))
    (value value)))

(define-method (variable=>config-file (conf <makefile-config-file>)
                                      (name <string>)
                                      (value <top>)
                                      (port <port>))
  (format port
          "~a=~a\n"
          name
          (format-value/makefile value)))

(define-method (variable=>config-file (conf <makefile-config-file>)
                                      (name <string>)
                                      (pkg <c-package>)
                                      (port <port>))
  (for-each
   (lambda (key+value)
     (format port
             "~a-~a=~a"
             name
             (car key+value)
             (cdr key+value)))
   `((cflags-only-I     . ,(c-package-cflags-only-I pkg))
     (cflags-only-other . ,(c-package-cflags-only-other pkg))
     (libs-only-L       . ,(c-package-libs-only-L pkg))
     (libs-only-l       . ,(c-package-libs-only-l pkg))
     (libs-only-other   . ,(c-package-libs-only-other pkg)))))
