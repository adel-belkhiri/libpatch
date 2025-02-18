(define-module (project package)
  #:use-module (oop goops)
  #:use-module (project oop)
  #:export (<package>
            default-package-resolver
            package
            package?
            package-name
            package-version
            package-minimum-version
            package-exists?
            package-required?
            package->variables
            resolve!))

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
   #:init-value %not-initialized
   #:type (type-or-uninitialized? procedure?))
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
   #:init-value #f))

(define-method (resolve! (pkg <package>))
  (let ((resolver (package-resolver pkg)))
    (if (unitialized? resolver)
        (default-package-resolver pkg)
        (resolver pkg))))

(define-generic default-package-resolver)

(define-generic package->variables)
