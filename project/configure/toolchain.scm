(define-module (project configure toolchain)
  #:use-module (project popen)
  #:use-module (srfi srfi-26)
  #:export (toolchain-support-flags?))

(define (toolchain-support-flags? toolchain . flags)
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
