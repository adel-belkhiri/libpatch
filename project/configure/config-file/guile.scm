(define-module (project configure config-file guile)
  #:use-module (ice-9 match)
  #:use-module (oop goops)
  #:use-module (project configure config-file)
  #:use-module (project package c)
  #:use-module (project oop)
  #:export (<guile-config-file>
            guile-config-file
            guile-config-file?))

;;; Commentary:
;;;
;;; A Guile config file export the configuration in a Guile module.
;;;
;;; The namespace is used as the name of the module, and thus should reflect the
;;; path of the config file.
;;;
;;; All exported variables are public.
;;;
;;; A <c-package> object can be exported as an alist.
;;;
;;; Code:

(define-project-class <guile-config-file> (<config-file>))

(define format-value/scheme
  (match-lambda
    ((? list? value)
     (format #f "(list~{ ~a~})"
             (map format-value/scheme value)))
    ((? symbol? value)
     (format #f "(quote ~a)" value))
    ((? string? value)
     (format #f "~s" value))
    (value value)))

(define-method (variable=>config-file (conf <guile-config-file>)
                                      (name <string>)
                                      (value <top>)
                                      (port <port>))
  (format port
          "(define-public ~a ~a)\n"
          name
          (format-value/scheme value)))

(define-method (variable=>config-file (conf <guile-config-file>)
                                      (name <string>)
                                      (pkg <c-package>)
                                      (port <port>))
  (format port
          "(define-public ~a '~s)\n"
          name
          `((cflags-only-I     . ,(c-package-cflags-only-I pkg))
            (cflags-only-other . ,(c-package-cflags-only-other pkg))
            (libs-only-L       . ,(c-package-libs-only-L pkg))
            (libs-only-l       . ,(c-package-libs-only-l pkg))
            (libs-only-other   . ,(c-package-libs-only-other pkg)))))



(define-method (begin-config-file (conf <guile-config-file>) (port <port>))
  (format port "(define-module (~a))\n" (config-file-namespace conf)))
