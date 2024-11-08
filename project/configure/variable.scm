(define-module (project configure variable)
  #:use-module (ice-9 match)
  #:use-module (oop goops)
  #:use-module (project configure guess)
  #:use-module (project oop)
  #:export (<variable>
            %standard-directory-variables
            variable
            variable?
            variable-name
            variable-value
            set-variable-value!))

(define-project-class <variable> ()
  (name
   #:getter variable-name
   #:init-value #f
   #:init-keyword #:name
   #:type string?)
  (value
   #:accessor variable-value%
   #:init-value #f
   #:init-keyword #:value))

(define-method (variable-value (var <variable>))
  (let ((value (variable-value% var)))
    (if (promise? value)
        (force value)
        value)))

(define-method (set-variable-value! (var <variable>) (value <top>))
  (set! (variable-value% var) value))

(define %standard-directory-variables
  (let* ((prefix
          (variable
           (name "prefix")
           (value "/usr/local")))
         (exec-prefix
          (variable
           (name "exec-prefix")
           (value
            (delay (variable-value prefix)))))
         (datarootdir
          (variable
           (name "datarootdir")
           (value (delay
                    (string-append
                     (variable-value prefix) "/share")))))
         (localstatedir
          (variable
           (name "localstatedir")
           (value (delay
                    (string-append
                     (variable-value prefix) "/var")))))
         (docdir
          (variable
           (name "docdir")
           (value (delay
                    (string-append
                     (variable-value datarootdir) "/doc")))))
         (mandir
          (variable
           (name "mandir")
           (value (delay
                    (string-append
                     (variable-value datarootdir) "/man")))))
         (build
          (variable
           (name "build")
           (value (guess-build)))))
    (list
     prefix
     exec-prefix
     (variable
      (name "bindir")
      (value (delay (string-append (variable-value exec-prefix) "/bin"))))
     (variable
      (name "sbindir")
      (value (delay (string-append (variable-value exec-prefix) "/sbin"))))
     (variable
      (name "libexecdir")
      (value (delay (string-append (variable-value exec-prefix) "/libexec"))))
     datarootdir
     (variable
      (name "datadir")
      (value (delay (variable-value datarootdir))))
     (variable
      (name "sysconfdir")
      (value (delay (string-append (variable-value prefix) "/etc"))))
     (variable
      (name "sharedstatedir")
      (value (delay (string-append (variable-value prefix) "/com"))))
     localstatedir
     (variable
      (name "runstatedir")
      (value (delay (string-append (variable-value localstatedir) "/run"))))
     (variable
      (name "includedir")
      (value (delay (string-append (variable-value prefix) "/include"))))
     (variable
      (name "oldincludedir")
      (value "/usr/include"))
     docdir
     (variable
      (name "infodir")
      (value (delay (string-append (variable-value datarootdir) "/info"))))
     (variable
      (name "htmldir")
      (value (delay (variable-value docdir))))
     (variable
      (name "dvidir")
      (value (delay (variable-value docdir))))
     (variable
      (name "pdfdir")
      (value (delay (variable-value docdir))))
     (variable
      (name "psdir")
      (value (delay (variable-value docdir))))
     (variable
      (name "libdir")
      (value (delay (string-append (variable-value exec-prefix) "/lib"))))
     (variable
      (name "lispdir")
      (value (delay (string-append (variable-value datarootdir)
                                   "/emacs/site-lisp"))))
     (variable
      (name "localedir")
      (value (delay (string-append (variable-value datarootdir) "/locale"))))
     mandir
     (variable
      (name "srcdir")
      (value  (lambda* (#:key unique-file #:allow-other-keys)
                (guess-srcdir unique-file))))
     (variable
      (name "builddir")
      (value  (delay (canonicalize-path (getcwd)))))
     build
     (variable
      (name "host")
      (value (delay (variable-value build))))
     (variable
      (name "target")
      (value (delay (variable-value build)))))))

(define-method (write (this <variable>) port)
  (format port "#<<variable> ~a=~a>"
          (variable-name this)
          (variable-value% this)))
