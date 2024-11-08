(define-module (project configure config-file)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 format)
  #:use-module (ice-9 match)
  #:use-module (ice-9 regex)
  #:use-module (project configure option)
  #:use-module (project configure package)
  #:use-module (project configure states)
  #:use-module ((project popen) #:select (the-null-port))
  #:use-module (project oop)
  #:use-module (oop goops)
  #:use-module (srfi srfi-26)
  #:export (<config-file>
            <c-config-file>
            <mk-config-file>
            <scm-config-file>
            c-config-file?
            config-file-namespace
            config-file-path
            config-file-port
            config-file?
            export-config
            export-option
            mk-config-file?
            prepare-export
            scm-config-file?)
  #:export-syntax (c-config-file
                   config-file
                   mk-config-file
                   scm-config-file))

(define-project-class <config-file> ()
  (path
   #:getter config-file-path
   #:init-value #f
   #:init-keyword #:path
   #:type string?)
  (port
   #:getter config-file-port
   #:init-form the-null-port
   #:init-keyword #:port
   #:type port?)
  (namespace
   #:getter config-file-namespace
   #:init-value ""
   #:init-keyword #:namespace
   #:type (lambda (this) (or (string? this) (not this)))))

(define-method (export-config (variables <list>) (conf <config-file>))
  (for-each
   (lambda (name+value)
     (export-variable conf (car name+value) (cdr name+value)))
   variables))

(define-method (prepare-export (this <config-file>))
  (slot-set! this 'port (open-output-file (config-file-path this))))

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

(define-method (export-variable (conf <c-config-file>)
                                (name <string>)
                                (value <top>))
  (let ((c-name (name->c-name name))
        (out (config-file-port conf)))
    (if (not value)
        (format out "/* #undef ~a~a */\n"
                (config-file-namespace conf)
                c-name)
        (format out "#define ~a~a ~a\n"
                (config-file-namespace conf)
                c-name
                (format-value/c value)))))

(define-method (export-variable (conf <c-config-file>)
                                (name <string>)
                                (value <list>))
  ;; NO OP.
  #f)

(define-method (export-variable (conf <c-config-file>)
                                (name <string>)
                                (pkg <package>))
  ;; NO OP.
  #f)

(define-project-class <mk-config-file> (<config-file>))

(define format-value/mk
  (match-lambda
    ((? boolean? value)
     (if value "1" ""))
    ((? list? value)
     (format #f "~{ ~a~}"
             (map format-value/mk value)))
    (value value)))

(define-method (export-variable (conf <mk-config-file>)
                                (name <string>)
                                (value <top>))
  (format (config-file-port conf)
          "~a=~a\n"
          name
          (format-value/mk value)))

(define-method (export-variable (conf <mk-config-file>)
                                (name <string>)
                                (pkg <package>))
  (for-each
   (lambda (key+value)
     (format (config-file-port conf)
             "~a-~a=~a"
             name
             (car key+value)
             (cdr key+value)))
   `((cflags-only-I     . ,(package-cflags-only-I pkg))
     (cflags-only-other . ,(package-cflags-only-other pkg))
     (libs-only-L       . ,(package-libs-only-L pkg))
     (libs-only-l       . ,(package-libs-only-l pkg))
     (libs-only-other   . ,(package-libs-only-other pkg)))))

(define-project-class <scm-config-file> (<config-file>))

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

(define-method (export-variable (conf <scm-config-file>)
                                (name <string>)
                                (value <top>))
  (format (config-file-port conf)
          "(define-public ~a ~a)\n"
          name
          (format-value/scheme value)))

(define-method (export-variable (conf <scm-config-file>)
                                (name <string>)
                                (pkg <package>))
  (format (config-file-port conf)
          "(define-public ~a '~s)\n"
          name
          `((cflags-only-I     . ,(package-cflags-only-I pkg))
            (cflags-only-other . ,(package-cflags-only-other pkg))
            (libs-only-L       . ,(package-libs-only-L pkg))
            (libs-only-l       . ,(package-libs-only-l pkg))
            (libs-only-other   . ,(package-libs-only-other pkg)))))

(define-method (export-config (variables <list>) (conf <scm-config-file>))
  (format (config-file-port conf)
          "(define-module (~a))\n"
          (config-file-namespace conf))
  (next-method))
