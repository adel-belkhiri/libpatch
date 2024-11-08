(define-module (project popen)
  #:use-module (srfi srfi-1)
  #:use-module (ice-9 binary-ports)
  #:use-module (ice-9 popen)
  #:export (popen
            the-null-port))

(define the-null-port
  (open-file "/dev/null" "w"))

(define* (popen program arguments
                #:key
                (input #f)
                (output (current-output-port))
                (error (current-error-port)))
  (parameterize ((current-output-port output)
                 (current-error-port error))
    (let ((pipe (apply open-pipe* OPEN_WRITE program arguments)))
      (when input
        (let loop ()
          (let ((bytes (get-bytevector-some input)))
            (unless (eof-object? bytes)
              (put-bytevector pipe bytes)
              (loop)))))
      (close-pipe pipe))))
