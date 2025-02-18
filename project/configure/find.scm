(define-module (project configure find)
  #:use-module (project configure progress)
  #:use-module ((project file-system find) #:prefix fs:)
  #:use-module (project utils colors))

;;; Commentary:
;;;
;;; Wrappers around (project file-system find) for logging progress during
;;; configuration.
;;;
;;; Code:

(define-syntax-rule (define-find-wrapper wrapper-name type proc-name)
  (begin
    (define (wrapper-name file . rest)
      (with-nest-progress
          ("looking for ~a ~a" type (colorize-string file %emphase-color))
          (let ((found (apply proc-name file rest)))
            (if found
                (progress "~a ~a -> ~a"
                          (colorize-string "OK" %found-color)
                          file
                          (colorize-string found %file-color))
                (progress "~a ~a"
                          (colorize-string "NO" %missing-color)
                          file))
            found)))
    (export wrapper-name)))

(define-find-wrapper find-binary "binary" fs:find-binary)
(define-find-wrapper find-header "header" fs:find-header)
(define-find-wrapper find-library "library" fs:find-library)
(define-find-wrapper find-guile-module "Guile module" fs:find-guile-module)
