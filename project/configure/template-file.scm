(define-module (project configure template-file)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 regex)
  #:use-module (ice-9 textual-ports)
  #:use-module (oop goops)
  #:use-module (project configure states)
  #:use-module (project file-system)
  #:use-module (project oop)
  #:export (<template-file>
            template-file
            template-file?
            template-file-input
            template-file-output
            template-file-mode
            template-file->file))

;;; Commentary:
;;;
;;; Template files generator.  This is similar to what Automake does with `*.in' files.
;;;
;;; Any variables has defined in the user configuration script can be used by
;;; putting its name in between a pair of `@'.  For example `@libdir@'.
;;;
;;; This works by scanning the template and substituting expansion using a
;;; regular expression.
;;;
;;; Code:

;;; INPUT is the template file to be used.  Must be a string to a path in the
;;; source directory.
;;;
;;; MODE is the file mode to change on the final output.  By default, the file
;;; permission is 644 (rw-r--r--).
;;;
;;; OUTPUT is the final output path.  By default it is false and will be derived
;;; from the INPUT by removing the `.in' suffix if any.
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

;;; Either TPL has an output defined by the user or it is derived from the input
;;; path with the .in suffix removed.
(define-method (template-file-output (tpl <template-file>))
  (or (template-file-output% tpl)
      (let ((input (template-file-input tpl)))
        (substring input
                   0 (- (string-length input)
                        (string-suffix-length ".in" input))))))

;;; FIXME: This won't work for more complex name.
(define %default-template-regex
  (make-regexp "@([a-zA-Z_-]+)@"))


;;; Given template TPL and the associative list VARIABLES, substitute the
;;; template.
;;;
;;; #:template-regex can be used to override the default template regex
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
                         (push-error!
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
