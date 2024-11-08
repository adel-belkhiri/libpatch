(define-module (project configure option)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 match)
  #:use-module (oop goops)
  #:use-module (project configure guess)
  #:use-module (project configure variable)
  #:use-module (project oop)
  #:export (<option>
            %standard-directory-options
            option
            option?
            option-synopsis
            option-switch
            option-action))

(define-project-class <option> ()
  (switch
   #:accessor option-switch
   #:init-value #f
   #:init-keyword #:switch
   #:type string?)
  (action
   #:getter option-action
   #:init-value #f
   #:init-keyword #:action
   #:type procedure?)
  (synopsis
   #:getter option-synopsis
   #:init-value ""
   #:init-keyword #:synopsis
   #:type string?))

(define (make-standard-option name)
  (option
   (switch name)
   (action
    (lambda* (conf value #:key variables #:allow-other-keys)
      (let ((var (assoc-ref variables name)))
        (if var
            (set-variable-value! var value)
            (raise-exception
             (make-exception
              (make-programming-error)
              (make-exception-with-irritants name)
              (make-exception-with-message
               "Unknown variable")))))))))

(define %standard-directory-options
  (map
   make-standard-option
   '("prefix"
     "exec-prefix"
     "datarootdir"
     "localstatedir"
     "docdir"
     "mandir"
     "build"
     "bindir"
     "sbindir"
     "libexecdir"
     "datadir"
     "sysconfdir"
     "sharedstatedir"
     "runstatedir"
     "includedir"
     "oldincludedir"
     "infodir"
     "htmldir"
     "dvidir"
     "pdfdir"
     "psdir"
     "libdir"
     "lispdir"
     "localedir"
     "srcdir"
     "builddir"
     "host"
     "target")))
