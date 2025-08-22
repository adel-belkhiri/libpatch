(define-module (project configure toolchain c)
  #:use-module (project file-system temp)
  #:use-module (project io)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 format)
  #:use-module (ice-9 match)
  #:use-module (ice-9 textual-ports)
  #:use-module (project subprocess)
  #:use-module (srfi srfi-26)
  #:export (c-toolchain-support-flags?
            c-toolchain-print-expression))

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

(define* (c-toolchain-print-expression toolchain fmt expression
                                       #:key (includes '()))
  (define (make-c-program)
    (format #f "\
#include <stdio.h>
~{#include ~a\n~}
int main(void)
{
	printf(\"~a\", ~a);
	return 0;
}
" includes fmt expression))

  (with-temporary-file
   (lambda (binary-port)
     (let ((binary-path (port-filename binary-port))
           (c-program (make-c-program)))
       (call-with-input-string c-program
         (lambda (c-program-port)
           (let ((status (status:exit-val
                          (popen toolchain
                                 '("-Werror"
                                   "-o" "/dev/stdout"
                                   "-x" "c" "/dev/stdin")
                                 #:input c-program-port
                                 #:output binary-port))))
             (unless (and=> (status:exit-val status)
                            (cut = EXIT_SUCCESS <>))
               (raise-exception
                (make-exception
                 (make-external-error)
                 (make-exception-with-origin status)
                 (make-exception-with-irritants c-program)
                 (make-exception-with-message
                  "Error while compiling C program"))))
             ;; On Linux, the file needs to be closed before executing it.
             (chmod binary-port #o755)
             (close-port binary-port)
             (match-let* (((in . out) (pipe))
                          (status (popen binary-path '() #:output out)))
               (close-port out)
               (let ((result (get-line in)))
                 (close-port in)
                 (unless (and=> (status:exit-val status)
                                (cut = EXIT_SUCCESS <>))
                   (raise-exception
                    (make-exception
                     (make-external-error)
                     (make-exception-with-origin status)
                     (make-exception-with-irritants c-program)
                     (make-exception-with-message
                      "Error while running compiled C program"))))
                 result)))))))))
