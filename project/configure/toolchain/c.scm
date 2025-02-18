(define-module (project configure toolchain c)
  #:use-module (project io)
  #:use-module (project subprocess)
  #:use-module (srfi srfi-26)
  #:export (c-toolchain-support-flags?))

;;; Commentary:
;;;
;;; Some C toolchain helpers to detect features.
;;;
;;; Code:

;;; Determine if TOOLCHAIN supports all the FLAGS.
;;;
;;; This works by compiling a dummy program.
(define (c-toolchain-support-flags? toolchain . flags)
  (call-with-input-string "int main() { return 0; }"
    (lambda (c-program)
      (and=> (status:exit-val
              (popen toolchain
                     (append flags
                             '("-Werror"
                               "-o" "/dev/null"
                               "-x" "c" "/dev/stdin"))
                     #:input c-program
                     #:output the-null-port
                     #:error the-null-port))
             (cut = EXIT_SUCCESS <>)))))
