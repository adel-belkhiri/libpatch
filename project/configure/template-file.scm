(define-module (project configure template-file)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 regex)
  #:use-module (ice-9 textual-ports)
  #:use-module (oop goops)
  #:use-module (project configure states)
  #:use-module (project file-system)
  #:use-module (project oop)
  #:export (<template-file>
            template-file?
            template-file-input
            template-file-output
            template-file-mode
            template-file->file)
  #:export-syntax (template-file))

(define-project-class <template-file> ()
  (input
   #:getter template-file-input
   #:init-value #f
   #:init-keyword #:input
   #:type string?)
  (mode
      #:getter template-mode
      #:init-value #o644
      #:init-keyword #:mode)
  (output
   #:getter template-file-output%
   #:init-value #f
   #:init-keyword #:output))

(define-method (template-file-output (tpl <template-file>))
  (or (template-file-output% tpl)
      (let ((input (template-file-input tpl)))
        (substring input
                   0 (- (string-length input)
                        (string-suffix-length ".in" input))))))

(define %default-template-regex
  (make-regexp "@([a-zA-Z_-]+)@"))

(define* (template-file->file tpl variables
                              #:key
                              (template-regex %default-template-regex))
  (mkdir-p (dirname (template-file-output tpl)))
  (call-with-output-file (template-file-output tpl)
    (lambda (output)
      (call-with-input-file (string-append
                             (current-srcdir) "/"
                             (template-file-input tpl))
        (lambda (input)
          (let lp ((k 1)
                   (line (get-line input)))
            (unless (eof-object? line)
              (regexp-substitute/global
               output
               template-regex
               line
               'pre
               (lambda (m)
                 (let ((var (match:substring m 1)))
                   (let ((key+value (assoc var variables)))
                     (if (not key+value)
                         (raise-exception
                          (make-exception
                           (make-exception-with-origin
                            (format #f "~a:~a" (port-filename input) k))
                           (make-exception-with-irritants var)
                           (make-exception-with-message
                            "Unknown template variable")))
                         (cdr key+value)))))
               'post)
              (newline output)
              (lp (1+ k) (get-line input))))))))
  (chmod (template-file-output tpl)
         (template-mode tpl)))
