(define-module (project configure config-file)
  #:use-module (oop goops)
  #:use-module (project oop)
  #:export (<config-file>
            begin-config-file
            config-file-namespace
            config-file-path
            config-file
            config-file?
            end-config-file
            variable=>config-file
            variables=>config-file))

;;; Commentary:
;;;
;;; Config files are where variables are to be exported and consume by external
;;; tools.
;;;
;;; A config file has a path, relative to the build directory, and a namespace.
;;; The namespace is only relevant for the sub-class of <config-file>.
;;;
;;; Code:

(define-project-class <config-file> ()
  (path
   #:getter config-file-path
   #:init-value #f
   #:init-keyword #:path
   #:type string?)
  (namespace
   #:getter config-file-namespace
   #:init-value ""
   #:init-keyword #:namespace
   #:type (lambda (this) (or (string? this) (not this)))))

(define-method (variables=>config-file (variables <list>) (conf <config-file>))
  (call-with-output-file (config-file-path conf)
    (lambda (port)
      (begin-config-file conf port)
      (for-each
       (lambda (name+value)
         (variable=>config-file conf (car name+value) (cdr name+value) port))
       variables)
      (end-config-file conf port))))

(define-method (begin-config-file (conf <config-file>)
                                  (port <port>))
  #f)

(define-method (end-config-file (conf <config-file>)
                                (port <port>))
  #f)

(define-method (variable=>config-file (conf <config-file>)
                                      (name <string>)
                                      (value <top>)
                                      (port <port>))
  #f)
