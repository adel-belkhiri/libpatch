(define-module (project build manpage emacs-org)
  #:use-module (oop goops)
  #:use-module (project oop)
  #:use-module (project build)
  #:export (<manpage>
            manpage))

(define-project-class <manpage> (<buildable>)
  (highlight?
   #:getter manpage-highlight?
   #:init-value #f
   #:init-keyword #:highlight?
   #:type boolean?))

(define-method (build (this <manpage>))
  (let ((inputs (inputs-of this))
        (output (output-of this)))
    (invoke (format #f "MAN\t~a" output)
            (list "emacs"
                  (car inputs)
                  "--quick"
                  "--batch"
                  (make-wrapped-string
                   (format #f "--eval=
(progn
  (require 'ox-man)
  (setq org-man-source-highlight ~a)
  (setq make-backup-files nil)
  (let ((inhibit-message \"(Shell command succeeded with no output)\"))
    (org-export-to-file 'man \"~a\")))
"
                           (if (manpage-highlight? this) 't 'nil)
                           output))))))
