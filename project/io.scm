(define-module (project io)
  #:export (the-null-port))

;;; Commentary:
;;;
;;; I/O utilities.
;;;
;;; Code:

;;; Used to direct outputs to nothing.
(define the-null-port
  (open-file "/dev/null" "w"))
