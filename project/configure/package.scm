(define-module (project configure package)
  #:use-module (oop goops)
  #:use-module (project configure pkg-config)
  #:use-module (project configure variable)
  #:use-module (project oop)
  #:export (<package>
            package
            package?
            package-name
            package-version
            package-minimum-version
            package-exists?
            package-required?
            package-libs-only-l
            package-libs-only-other
            package-libs-only-L
            package-cflags-only-I
            package-cflags-only-other
            package->variables
            resolve))

(define (%pkg-config-resolver pkg)
  (let ((name (package-name pkg)))
    (set! (package-exists? pkg) (exists? name))
    (when (package-exists? pkg)
      (set! (package-version pkg)
            (modversion name))
      (set! (package-libs-only-l pkg)
            (libs-only-l name))
      (set! (package-libs-only-other pkg)
            (libs-only-other name))
      (set! (package-libs-only-L pkg)
            (libs-only-L name))
      (set! (package-cflags-only-I pkg)
            (cflags-only-I name))
      (set! (package-cflags-only-other pkg)
            (cflags-only-other name)))))

(define-project-class <package> ()
  (name
   #:getter package-name
   #:init-keyword #:name
   #:init-value #f
   #:type string?)
  (required?
   #:getter package-required?
   #:init-keyword #:required?
   #:init-value #t
   #:type boolean?)
  (resolver
   #:accessor package-resolver
   #:init-keyword #:resolver
   #:init-value %pkg-config-resolver
   #:type procedure?)
  (exists?
   #:accessor package-exists?
   #:init-value #f
   #:type boolean?)
  (version
   #:accessor package-version
   #:init-keyword #:version
   #:init-value #f)
  (minimum-version
   #:accessor package-minimum-version
   #:init-keyword #:minimum-version
   #:init-value #f)
  (libs-only-l
   #:accessor package-libs-only-l
   #:init-keyword #:libs-only
   #:init-value "")
  (libs-only-other
   #:accessor package-libs-only-other
   #:init-keyword #:libs-only-other
   #:init-value "")
  (libs-only-L
   #:accessor package-libs-only-L
   #:init-keyword #:libs-only-L
   #:init-value "")
  (cflags-only-I
   #:accessor package-cflags-only-I
   #:init-keyword #:cflags-only-I
   #:init-value "")
  (cflags-only-other
   #:accessor package-cflags-only-other
   #:init-keyword #:cflags-only-other
   #:init-value ""))

(define-method (initialize (pkg <package>) initargs)
  (next-method))

(define-method (resolve (pkg <package>))
  ((package-resolver pkg) pkg))

(define-method (package->variables (pkg <package>))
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
              (package-libs-only-other pkg)
              (package-libs-only-l pkg)))
           package-libs-only-L
           package-cflags-only-I
           package-cflags-only-other))))
