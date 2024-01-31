(define-module (.configure configuration)
  #:use-module (.configure colors)
  #:use-module (.configure config-file)
  #:use-module (.configure guess)
  #:use-module (.configure oop)
  #:use-module (.configure option)
  #:use-module (.configure package)
  #:use-module (.configure progress)
  #:use-module (.configure states)
  #:use-module (.configure template-file)
  #:use-module (.configure variable)
  #:use-module (.configure version)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 format)
  #:use-module (ice-9 hash-table)
  #:use-module (ice-9 match)
  #:use-module (oop goops)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module ((srfi srfi-37) #:prefix srfi:)
  #:use-module (system base target)
  #:export (<configuration>
            configuration
            configuration-unique-file
            configuration-arguments
            configuration-packages
            configuration-variables
            configuration-options
            configuration-templates
            configuration-config-files
            configuration-status-file
            configure))

(define-configure-class <configuration> ()
  (unique-file
   #:getter configuration-unique-file
   #:init-value #f
   #:init-keyword #:unique-file
   #:type string?)
  (arguments
   #:getter configuration-arguments
   #:init-value '()
   #:init-keyword #:arguments
   #:type list?)
  (packages
   #:getter configuration-packages
   #:init-value '()
   #:init-keyword #:packages
   #:type list?)
  (variables
   #:getter configuration-variables
   #:init-value '()
   #:init-keyword #:variables
   #:type list?)
  (options
   #:getter configuration-options
   #:init-value '()
   #:init-keyword #:options
   #:type list?)
  (templates
   #:getter configuration-templates
   #:init-value '()
   #:init-keyword #:templates
   #:type list?)
  (config-files
   #:getter configuration-config-files
   #:init-value '()
   #:init-keyword #:config-files
   #:type list?)
  (status-file
   #:getter configuration-status-file
   #:init-value "config.status"
   #:init-keyword #:status-file
   #:type string?))

(define (split-environ env)
  (let lp ((k 0))
    (if (char=? (string-ref env k) #\=)
        (list (string-take env k)
              (string-drop env (1+ k)))
        (lp (1+ k)))))

(define (make-config-status path)
  (progress "creating configuration status -> ~a"
            (colorize-string path %file-color))
  (call-with-output-file path
    (cut format <> "\
#!/bin/sh
[ \"$#\" == \"0\" ] && exec -c $0 \"\"
~{export ~a\n~}
exec ~a~{ '~a'~}
"
         (sort
          (map
           (match-lambda
             ((name value)
              (format #f "~a='~a'" name value)))
           (filter
            (match-lambda
              ((or ("_" _) ("SHLVL" _)) #f)
              (_ #t))
            (map split-environ (environ))))
          string<)
         (canonicalize-path (car (program-arguments)))
         (cdr (program-arguments))))
  (chmod path #o755))

(define (create-templates templates variables)
  (with-nest-progress
   ("creating ~a template file~:p" (length templates))
   (for-each
    (lambda (tpl)
      (progress "~a -> ~a"
                (colorize-string (template-file-input tpl) %file-color)
                (colorize-string (template-file-output tpl) %file-color))
      (template-file->file tpl variables))
    templates)))

(define (export-configurations variables configurations)
  (with-nest-progress
   ("exporting ~a configuration file~:p" (length configurations))
   (for-each
    (lambda (conf)
      (prepare-export conf)
      (progress "~a"
                (colorize-string
                 (port-filename (config-file-port conf))
                 %file-color))
      (export-config variables conf))
    configurations)))

(define (longest-string lst n)
  (if (null? lst)
      n
      (let ((len (string-length (car lst))))
        (longest-string (cdr lst)
                        (max len n)))))

(define (normalize-options options)
  (let ((max-name (longest-string (map first options) 0))
        (max-synopsis (longest-string (map second options) 0)))
    (map
     (lambda (option)
       (match option
         ((name synopsis)
          (list
           (string-pad-right name max-name)
           (string-pad-right synopsis max-synopsis)))))
     options)))

(define (make-usage conf-options)
  (format #f
          "\
Usage: ~a [OPTION]... [VAR=VALUE]...

To assign environment variables (e.g., CC, CFLAGS...), specify them as
VAR=VALUE.  See below for descriptions of some of the useful variables.

~{    ~{~a    ~a~}\n~}
"
          (car (program-arguments))
          (normalize-options
           (cons
            (list "-h, --help" "display this message")
            (map
             (lambda (conf-option)
               (list
                (string-append "--" (option-switch conf-option))
                (option-synopsis conf-option)))
             conf-options)))))

(define (make-help-option conf-options options)
  (let ((usage (make-usage conf-options)))
    (srfi:option '(#\h "help") #f #f
                 (lambda _
                   (display usage)
                   (exit EXIT_SUCCESS)))))

(define (conf-option->option conf-option state)
  (srfi:option (list (option-switch conf-option)) #f #t
               (lambda (_ name value variables)
                 (apply
                  (option-action conf-option)
                  conf-option value
                  state)
                 variables)))

(define* (parse-options args conf-options #:key variables #:rest state)
  (with-nest-progress
   "parsing command line options"
   (let ((options
          (map (lambda (opt)
                 (conf-option->option opt state))
               conf-options)))
     (srfi:args-fold
      args
      (cons
       (make-help-option conf-options options)
       options)
      (lambda (_ name value variables)
        (progress "ignoring unknown argument ~a"
                  (colorize-string name %emphase-color))
        variables)
      (lambda (operand variables)
        (let ((k (string-index operand #\=)))
          (unless k
            (raise-exception
             (make-exception
              (make-external-error)
              (make-exception-with-origin
               (list "programm agruments" args))
              (make-exception-with-irritants operand)
              (make-exception-with-message
               "Bad format of option"))))
          (let* ((name (string-take operand k))
                 (value (string-drop operand (1+ k)))
                 (var (assoc-ref variables name)))
            (if var
                (begin
                  (set-variable-value! var value)
                  variables)
                (acons
                 name
                 (variable
                  (name name)
                  (value value))
                 variables)))))
      variables))))

(define (expand-variables variables states)
  (with-nest-progress
   "expanding variables"
   (map
    (lambda (name+var)
      (let ((name (car name+var))
            (value (variable-value (cdr name+var))))
        (cons name
              (cond
               ((promise? value)
                (force value))
               ((procedure? value)
                (apply value states))
               (else value)))))
    variables)))

(define (must-exists! unique-file srcdir)
  (unless (false-if-exception
           (canonicalize-path
            (string-append srcdir "/" unique-file)))
    (raise-exception
     (make-exception
      (make-external-error)
      (make-exception-with-irritants
       `((source-directory . ,srcdir)
         (unique-file . ,unique-file)))
      (make-exception-with-message
       "Missing unique file in source directory")))))

(define (resolve-packages packages)
  (with-nest-progress
   ("resolving ~a packages" (length packages))
   (for-each
    (lambda (pkg)
      (resolve pkg)
      (cond
       ((package-exists? pkg)
        (progress "~a ~a (~a)"
                  (colorize-string "OK" %found-color)
                  (package-name pkg)
                  (or (package-version pkg) "???"))
        (let ((version (package-version pkg))
              (min-version (package-minimum-version pkg)))
          (cond
           ((and min-version version (string-version<? version min-version)
                 (push-error!
                  (make-exception
                   (make-error)
                   (make-exception-with-origin
                    (list
                     (package-name pkg)
                     (object-source-origin pkg)))
                   (make-exception-with-irritants
                    `((minimum . ,min-version)
                      (have    . ,version)))
                   (make-exception-with-message
                    "Bad version of package")))))
           ((and min-version (not version))
            (push-error!
             (make-exception
              (make-error)
              (make-exception-with-origin
               (list
                (package-name pkg)
                (object-source-origin pkg)))
              (make-exception-with-irritants
               `((minimum . ,min-version)
                 (have    . "???")))
              (make-exception-with-message
               "Bad version of package"))))
           (else
            #t))))
       ((package-required? pkg)
        (progress "~a ~a"
                  (colorize-string "NO" %required-color)
                  (package-name pkg))
        (push-error!
         (make-exception
          (make-error)
          (make-exception-with-origin
           (object-source-origin pkg))
          (make-exception-with-irritants (package-name pkg))
          (make-exception-with-message
           "Missing required package"))))
       (else
        (progress "~a ~a"
                  (colorize-string "NO" %missing-color)
                  (package-name pkg))
        (push-error!
         (make-exception
          (make-warning)
          (make-exception-with-origin
           (object-source-origin pkg))
          (make-exception-with-irritants (package-name pkg))
          (make-exception-with-message
           "Missing optional package"))))))
    packages)))

(define (progress-exception exn)
  (let ((warning? (warning? exn)))
    (for-each
     (lambda (line)
       (cond
        ((string-null? line) #f)
        ((string=? line "ERROR:")
         (if warning?
             (progress (colorize-string "WARNING:"
                                        %warning-color))
             (progress (colorize-string "ERROR:"
                                        %error-color))))
        (else
         (progress line))))
     (string-split
      (call-with-output-string
        (lambda (port)
          (print-exception port
                           #f
                           (exception-kind exn)
                           (exception-args exn))))
      #\newline))))

(define (resolve-host variables)
  (let ((host
         (variable-value
          (find
           (lambda (var)
             (string=? (variable-name var) "host"))
           variables))))
    (progress "building for host ~a"
              (colorize-string host %emphase-color))
    host))

(define (configure% unique-file
                    arguments
                    packages
                    variables
                    templates
                    config-files
                    options
                    status)
  (with-accumulate-errors
   (lambda (variables warnings errors)
     (with-nest-progress
      "configuration summary"
      (with-nest-progress
       ("~a warning~:p" (length warnings))
       (for-each progress-exception warnings))
      (with-nest-progress
       ("~a error~:p" (length errors))
       (for-each progress-exception errors))
      (values variables warnings errors)))
   (lambda ()
     (let ((parsed-variables
            (apply
             parse-options
             arguments options
             `(#:variables
               ,(map
                 (lambda (var)
                   (cons (variable-name var) var))
                 variables)))))

       ;; Necessary for correctly guessing the toolchain
       (with-target (resolve-host variables)
                    (lambda ()
                      (resolve-packages packages)
                      (let* ((all-raw-variables
                              (append
                               (map
                                (lambda (pkg)
                                  (let ((name (package-name pkg)))
                                    (cons name
                                          (variable
                                           (name (package-name pkg))
                                           (value pkg)))))
                                packages)
                               parsed-variables))
                             (all-variables
                              (expand-variables
                               all-raw-variables
                               `(#:unique-file ,unique-file
                                 #:packages ,(map (lambda (pkg)
                                                    (cons (package-name pkg) pkg))
                                                  packages)
                                 #:variables ,all-raw-variables))))
                        (parameterize ((current-srcdir (assoc-ref all-variables "srcdir"))
                                       (current-builddir (assoc-ref all-variables "builddir")))
                          (must-exists! unique-file (current-srcdir))
                          (create-templates templates all-variables)
                          (export-configurations all-variables config-files))
                        #t
                        (make-config-status status)
                        all-variables)))))))

(define-method (configure (this <configuration>))
  (configure%
   (configuration-unique-file this)
   (configuration-arguments this)
   (configuration-packages this)
   (configuration-variables this)
   (configuration-templates this)
   (configuration-config-files this)
   (configuration-options this)
   (configuration-status-file this)))
