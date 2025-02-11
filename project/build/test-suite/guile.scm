(define-module (project build test-suite guile)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 string-fun)
  #:use-module (oop goops)
  #:use-module (project build)
  #:use-module (project oop)
  #:use-module (project test-driver guile)
  #:export (<guile-test-suite>
            guile-test-suite))

(define-project-class <guile-test-suite> (<buildable>)
  (script
   #:accessor test-suite-script
   #:init-value #f
   #:init-keyword #:script
   #:type string?)
  (options
   #:getter test-suite-options
   #:init-value '()
   #:init-keyword #:options
   #:type list?))

(define-method (display (this <guile-test-suite>) port)
  (format port "~a" (basename (test-suite-script this))))

(define-method (initialize (this <guile-test-suite>) initargs)
  (next-method)

  ;; Check script input.
  (unless (absolute-file-name? (test-suite-script this))
    (set! (test-suite-script this)
          (string-append (srcdir) "/" (test-suite-script this))))

  ;; Check output path.
  (let ((output (output-of this)))
    (cond
     ((not output)
      (set! (output-of this)
            (string-append
             (string-replace-substring
              (test-suite-script this) (srcdir) (builddir))
             ".log")))
     ((string? output)
      (unless (absolute-file-name? output)
        (set! (output-of this)
              (string-append (builddir) "/" output))))
     (else
      (raise-exception
       (make-exception
        (make-programming-error)
        (make-exception-with-origin (object-source-origin this))
        (make-exception-with-irritants output)
        (make-exception-with-message
         "invalid value of output for <guile-test-suite>"))))))

  ;; Insert script input onto inputs.
  (set! (inputs-of this)
               (cons (test-suite-script this) (inputs-of this))))

(define-method (build (this <guile-test-suite>))
  (build this '()))

(define-method (build (this <guile-test-suite>)
                      (env <list>))
  (require (inputs-of this))
  (apply run-test (test-suite-script this)
         #:log-file (output-of this)
         #:trs-file (string-replace-substring (output-of this) ".log" ".trs")
         #:environment env
         (test-suite-options this)))
