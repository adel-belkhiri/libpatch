(define-module (project package c)
  #:use-module (oop goops)
  #:use-module (project configure variable)
  #:use-module (project oop)
  #:use-module (project package)
  #:use-module (project utils pkg-config)
  #:export (<c-package>
            c-package
            c-package-libs-only-l
            c-package-libs-only-other
            c-package-libs-only-L
            c-package-cflags-only-I
            c-package-cflags-only-other))

(define-project-class <c-package> (<package>)
  (libs-only-l
   #:accessor c-package-libs-only-l
   #:init-keyword #:libs-only
   #:init-value "")
  (libs-only-other
   #:accessor c-package-libs-only-other
   #:init-keyword #:libs-only-other
   #:init-value "")
  (libs-only-L
   #:accessor c-package-libs-only-L
   #:init-keyword #:libs-only-L
   #:init-value "")
  (cflags-only-I
   #:accessor c-package-cflags-only-I
   #:init-keyword #:cflags-only-I
   #:init-value "")
  (cflags-only-other
   #:accessor c-package-cflags-only-other
   #:init-keyword #:cflags-only-other
   #:init-value ""))

(define-method (default-package-resolver (pkg <c-package>))
  (let ((name (package-name pkg)))
    (set! (package-exists? pkg) (exists? name))
    (when (package-exists? pkg)
      (set! (package-version pkg)
            (modversion name))
      (set! (c-package-libs-only-l pkg)
            (libs-only-l name))
      (set! (c-package-libs-only-other pkg)
            (libs-only-other name))
      (set! (c-package-libs-only-L pkg)
            (libs-only-L name))
      (set! (c-package-cflags-only-I pkg)
            (cflags-only-I name))
      (set! (c-package-cflags-only-other pkg)
            (cflags-only-other name)))))

(define-method (package->variables (pkg <c-package>))
  (let ((name-prefix
         (string-append "pkg-" (package-name pkg) "-")))
    (map
     (lambda (name method)
       (variable
        (name (string-append name-prefix name))
        (value (method pkg))))
     '("exists" "version"
       "libs-only-libs" "libs-only-L"
       "cflags-only-I" "cflags-only-other")
     (list package-exists?
           package-version
           (lambda (pkg)
             (string-append
              (c-package-libs-only-other pkg)
              (c-package-libs-only-l pkg)))
           c-package-libs-only-L
           c-package-cflags-only-I
           c-package-cflags-only-other))))
