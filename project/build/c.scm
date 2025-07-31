(define-module (project build c)
  #:use-module (ice-9 control)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 regex)
  #:use-module (ice-9 string-fun)
  #:use-module (ice-9 textual-ports)
  #:use-module (oop goops)
  #:use-module (project oop)
  #:use-module (project build)
  #:use-module (project file-system)
  #:use-module (project utils glob)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:export (<c-binary>
            <c++-binary>
            <c-object>
            c-binary
            c++-binary
            c-object
            current-base-cflags
            current-base-cppflags
            current-base-cxxflags
            current-base-ldflags
            current-base-libs
            current-c-toolchain
            current-cxx-toolchain))

;;; Configurations.
(define current-base-cppflags
  (make-parameter '()))

(define current-base-cflags
  (make-parameter '("-O2" "-g" "-Wall" "-Wextra" "-Werror")))

(define current-base-cxxflags
  (make-parameter '("-O2" "-g" "-Wall" "-Wextra" "-Werror")))

(define current-base-ldflags
  (make-parameter '()))

(define current-base-libs
  (make-parameter '()))

(define current-c-toolchain
  (make-parameter "cc"))

(define current-cxx-toolchain
  (make-parameter "c++"))

;;; Helpers.
(define (make-file-converter suffix)
  (lambda (file)
    (let ((k (string-rindex file #\.)))
      (string-append
       (substring/shared file 0 k)
       suffix))))

(define ->.o
  (make-file-converter ".o"))

(define ->.d
  (make-file-converter ".d"))

(define (diagnostics-color-flags)
  (if (isatty? (current-output-port))
      "-fdiagnostics-color=always"
      "-fdiagnostics-color=never"))

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;;; A <c-binary> is a buildable object that can build:
;;;
;;;	- Static executables:	(library? #f) (shared? #f)
;;;	- Dynamic executables:	(library? #f) (shared? #t)
;;;	- Static libraries:	(library? #t) (shared? #f)
;;;	- Dynamic libraries:	(library? #t) (shared? #t)
;;;
;;; The INPUTS of a <c-binary> must be a list of the following types:
;;;
;;;	- <string>:: The input is considered to be a path to source code.  If
;;;	the path is relative, it is transformed onto an absolute path by joining
;;;	the project source directory.  This path is then automatically
;;;	transformed onto a <c-object>.  The resulting <c-object> has its flags
;;;	inherited from its <c-binary> parent.  Valid path must match the glob
;;;	`*.c'.
;;;
;;;	- <c-binary>:: The input must be a library and is used in the build
;;;	method of <c-binary> to add required flags for linking against it.
;;;
;;;	- <c-object>:: <c-object> can be used directly instead of <string>.
;;;	However, they do not inherit flags from the <c-binary> parent.
;;;
;;; The OUPUT of a <c-binary> must be a string to a valid path.  The basename of
;;; the output should be meaningful for the desired output.  For example, `*.a'
;;; for static libraries and `*.so' for shared libraries.
;;;
;;; The EXTERNAL-DEPENDENCIES is a list of association list where the following
;;; keys are valid:
;;;
;;;	- cflags-only-I
;;;	- cflags-only-other
;;;	- libs-only-L
;;;	- libs-only-l
;;;	- libs-only-other
;;;
;;; The external dependencies are used in the build method <c-binary> to
;;; automatically augment add flags to the invokation of the toolchain.
;;;
;;; When building a <c-binary>, the following form is invoke:
;;;
;;;     TOOLCHAIN CPPFLAGS COLORFLAGS CFLAGS LDFLAGS -o OUTPUT INPUTS LIBS
;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
(define-project-class <c-binary> (<buildable>)
  (external-dependencies
   #:getter c-binary-external-dependencies
   #:init-value '()
   #:init-keyword #:external-dependencies
   #:type list?)
  (cppflags
   #:getter c-binary-cppflags
   #:init-value '()
   #:init-keyword #:cppflags
   #:type list?)
  (cflags
   #:getter c-binary-cflags
   #:init-value '()
   #:init-keyword #:cflags
   #:type list?)
  (cxxflags
   #:getter c-binary-cxxflags
   #:init-value '()
   #:init-keyword #:cxxflags
   #:type list?)
  (ldflags
   #:getter c-binary-ldflags
   #:init-value '()
   #:init-keyword #:ldflags
   #:type list?)
  (libs
   #:getter c-binary-libs
   #:init-value '()
   #:init-keyword #:libs
   #:type list?)
  (library?
   #:getter c-binary-library?
   #:init-value #f
   #:init-keyword #:library?
   #:type boolean?)
  (shared?
   #:getter c-binary-shared?
   #:init-value #t
   #:init-keyword #:shared?
   #:type boolean?)
  (toolchain
   #:getter c-binary-toolchain
   #:init-value #f
   #:init-keyword #:toolchain
   #:type (lambda (x) (or (string? x) (boolean? x)))))

(define-method (c-binary-static? (this <c-binary>))
  (not (c-binary-shared? this)))

(define-method (toolchain-of (this <c-binary>))
  (let ((toolchain (c-binary-toolchain this)))
    (if (string? toolchain)
        toolchain
        (current-c-toolchain))))

(define-method (cppflags-of (this <c-binary>))
  (append (current-base-cppflags)
          (dependencies-cppflags this)
          (c-binary-cppflags this)))

(define-method (cflags-of (this <c-binary>))
  (append (current-base-cflags)
          (dependencies-cflags this)
          (c-binary-cflags this)))

(define-method (ldflags-of (this <c-binary>))
  (append (current-base-ldflags)
          (dependencies-ldflags this)
          (map (lambda (lib)
                 (string-append "-L" (dirname (output-of lib))))
               (filter (cut is-a? <> <c-binary>) (inputs-of this)))
          (cond
           ((c-binary-library? this) '("-shared"))
           ((c-binary-shared? this) '())
           (else '("-static")))
          (c-binary-ldflags this)))

(define-method (inputs% (this <c-binary>))
  (map output-of
       (filter (negate (cut is-a? <> <c-binary>))
               (inputs-of this))))

(define-method (libs-of (this <c-binary>))
  (append
   (map (lambda (lib)
          (output-of lib))
        (filter (cut is-a? <> <c-binary>) (inputs-of this)))
   (dependencies-libs this)
   (c-binary-libs this)))

(define-method (build (this <c-binary>))
  (let* ((output (output-of this))
         (invoke-args
          (if (and (c-binary-library? this)
                   (c-binary-static? this))
              (list "ar" "rcs" output (map output-of (inputs-of this)))
              (list (toolchain-of this)
                    (diagnostics-color-flags)
                    (cflags-of this)
                    (ldflags-of this)
                    "-o" output
                    (inputs% this)
                    (libs-of this)))))
    (invoke
     (format #f "LINK\t~a" output)
     invoke-args)))

(define-method (initialize (bin <c-binary>) initargs)
  (next-method)
  (set! (inputs-of bin)
        (map
         (lambda (input)
           (if (string? input)
               (c-binary-input->c-object bin input)
               input))
         (inputs-of bin))))

(define-project-class <c++-binary> (<c-binary>))

(define-method (toolchain-of (this <c++-binary>))
  (let ((toolchain (c-binary-toolchain this)))
    (if (string? toolchain)
        toolchain
        (current-cxx-toolchain))))

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;;; A <c-object> is a buildable used by <c-binary> objects.  They can be created
;;; explicitly but most of the time they are created implicitly in the
;;; initializer of <c-binary>.  When created implicitely, a <c-object> inheirt
;;; the cppflags and cflags of its containing parent <c-binary> object.
;;; Furthermore, the slot pic? is determined based on the sharedness of its
;;; parent.
;;;
;;; When requird, a <c-object> will automatically rebuild its inputs list by
;;; adding any dependencies found in the corresponding `*.d' file of its output
;;; to the original list of inputs.
;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
(define-project-class <c-object> (<buildable>)
  (external-dependencies
   #:getter c-object-external-dependencies
   #:init-value '()
   #:init-keyword #:external-dependencies
   #:type list?)
  (saved-inputs-of
   #:accessor c-object-saved-inputs)
  (cppflags
   #:getter c-object-cppflags
   #:init-value '()
   #:init-keyword #:cppflags
   #:type list?)
  (cflags
   #:getter c-object-cflags
   #:init-value '()
   #:init-keyword #:cflags
   #:type list?)
  (cxxflags
   #:getter c-object-cxxflags
   #:init-value '()
   #:init-keyword #:cxxflags
   #:type list?)
  (toolchain
   #:getter c-binary-toolchain
   #:init-value #f
   #:init-keyword #:toolchain
   #:type (lambda (x) (or (string? x) (boolean? x))))
  (pic?
   #:getter c-object-pic?
   #:init-value #f
   #:init-keyword #:pic?
   #:type boolean?))

(define read-dependencies
  (let ((header-regex (make-regexp "[^ ]+\\.(h|hpp|c|cpp|cxx)")))
    (lambda (port)
      (let loop ((dependencies '()))
        (let ((line (get-line port)))
          (if (eof-object? line)
              dependencies
              (loop
               (let ((m (regexp-exec header-regex line)))
                 (if m
                     (cons (match:substring m) dependencies)
                     dependencies)))))))))

(define-method (require (this <c-object>))
  (let ((dependencies-file (->.d (output-of this))))
    (set! (inputs-of this)
          (append
           (c-object-saved-inputs this)
           (if (file-exists? dependencies-file)
               (call-with-input-file dependencies-file read-dependencies)
               '()))))
  (next-method))

(define-method (initialize (this <c-object>) initargs)
  (next-method)
  (set! (c-object-saved-inputs this) (inputs-of this)))

(define-method (c-object-find-source-input (this <c-object>))
  (let/ec return
    (for-each
     (lambda (input)
       (match-glob input
         (("*.c" "*.i")
          (return input 'c))
         (("*.S" "*.s")
          (return input 'asm))
         (("*.cpp" "*.cxx" "*.cc" "*.ii" "*.cp" "*.CPP" "*.c++" "*.C")
          (return input 'c++))
         (else #f)))
     (inputs-of this))
    (raise-exception
     (make-exception
      (make-programming-error)
      (make-exception-with-origin
       (object-source-origin this))
      (make-exception-with-irritants (inputs-of this))
      (make-exception-with-message
       "No valid source input found for <c-object>.")))))

(define-method (cppflags-of (this <c-object>))
  (cons "-MMD"
   (append (current-base-cppflags)
           (dependencies-cppflags this)
           (c-object-cppflags this))))

(define-method (cflags-of (this <c-object>))
  (append (current-base-cflags)
          (dependencies-cflags this)
          (c-object-cflags this)))

(define-method (cxxflags-of (this <c-object>))
  (append (current-base-cxxflags)
          (dependencies-cflags this)
          (c-object-cxxflags this)))

(define-method (build (this <c-object>))
  (call-with-values
      (lambda () (c-object-find-source-input this))
    (lambda (input type)

      (define output (output-of this))

      (define invoke-prefix
        (case type
          ((c asm) "CC")
          ((c++) "CXX")))

      (define invoke-args
        (case type
          ((c)
           (list (c-binary-toolchain this)
                 (cppflags-of this)
                 (diagnostics-color-flags)
                 (cflags-of this)
                 (if (c-object-pic? this) "-fPIC" "")
                 "-c" "-o" output input))
          ((c++)
           (list (c-binary-toolchain this)
                 (cppflags-of this)
                 (diagnostics-color-flags)
                 (cxxflags-of this)
                 (if (c-object-pic? this) "-fPIC" "")
                 "-c" "-o" output input))
          ((asm)
           (list (c-binary-toolchain this)
                 (diagnostics-color-flags)
                 "-c" "-o" output input))))

      (invoke (format #f "~a\t~a" invoke-prefix output) invoke-args))))

(define-method (clean! (this <c-object>))
  (next-method)
  (let ((dependencies-file (->.d (output-of this))))
    (when (file-exists? dependencies-file)
      (format (current-output-port)
              "\tRM\t~a\n" dependencies-file)
      (false-if-exception (delete-file dependencies-file)))))

(define (make-dependencies-flags-getter . types)
  (lambda (this)
    (append-map
     (lambda (dep)
       (append-map
        (lambda (type)
          (string-split
           (assq-ref dep type)
           #\space))
        types))
     (slot-ref this 'external-dependencies))))

(define dependencies-cppflags
  (make-dependencies-flags-getter 'cflags-only-I))

(define dependencies-cflags
  (make-dependencies-flags-getter 'cflags-only-other))

(define dependencies-ldflags
  (make-dependencies-flags-getter 'libs-only-L 'libs-only-other))

(define dependencies-libs
  (make-dependencies-flags-getter 'libs-only-l))

(define-method (c-binary-input->c-object (bin <c-binary>)
                                         (input <string>))
  (let ((output (string-replace-substring (->.o input) (srcdir) (builddir))))
    (c-object
     (inputs (list input))
     (output output)
     (external-dependencies (c-binary-external-dependencies bin))
     (cppflags (c-binary-cppflags bin))
     (cflags (c-binary-cflags bin))
     (cxxflags (c-binary-cxxflags bin))
     (toolchain (toolchain-of bin))
     (pic? (c-binary-library? bin)))))

(define-method (install-permissions (this <c-binary>))
  #o555)

(define-method (install/strip! (this <c-binary>))
  (install! this)
  (let ((target (string-append (install-location this) "/"
                               (basename (output-of this)))))
    (format (current-output-port) "\tSTRIP\t~a\n" target)
    (system* "objcopy" "--strip-unneeded" target)))
