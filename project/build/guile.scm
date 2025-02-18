(define-module (project build guile)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 string-fun)
  #:use-module (oop goops)
  #:use-module (project oop)
  #:use-module (project build)
  #:use-module (project file-system)
  #:use-module (project io)
  #:use-module (project subprocess)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:export (<guile-module>
            guile-module
            current-guile-toolchain))

(define current-guile-toolchain (make-parameter "guild"))

(define (make-file-converter suffix)
  (lambda (file)
    (let ((k (string-rindex file #\.)))
      (string-append
       (substring/shared file 0 k)
       suffix))))

(define ->.go (make-file-converter ".go"))

(define-project-class <guile-module> (<buildable>)
  (load-paths
   #:getter guile-module-load-paths
   #:init-value '()
   #:init-keyword #:load-paths
   #:type list?))

(define (&no-source-file! this)
  (raise-exception
   (make-exception
    (make-programming-error)
    (make-exception-with-origin
     (object-source-origin this))
    (make-exception-with-irritants (inputs-of this))
    (make-exception-with-message
     "Could not find any source file in <guile-module> inputs."))))

(define-method (initialize (this <guile-module>) initargs)
  (next-method)
  (unless (output-of this)
    (let ((source-file (find string? (inputs-of this))))
      (if source-file
          (set! (output-of this)
                (string-replace-substring (->.go source-file)
                                          (srcdir) (builddir)))
          (&no-source-file! this)))))

(define-method (build (this <guile-module>))
  (let ((source-file (find string? (inputs-of this)))
        (output (output-of this)))
    (if source-file
        (invoke (string-append "GUILD\t" output)
                (list (current-guile-toolchain)
                      "compile"
                      (map (cut list "-L" <>)
                           (guile-module-load-paths this))
                      "-o" output
                      source-file)
                #:stdout the-null-port)
        (&no-source-file! this))))
