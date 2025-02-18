(define-module (project subprocess)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (ice-9 binary-ports)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 popen)
  #:export (apply-in-subprocess
            popen))

;;; Commentary:
;;;
;;; Subprocess management that is safe for multi-threads environment.
;;;
;;; Code:


;;; FIXME: This helper is also present in (project oop).  This ought to be move
;;; someplace else to share it.  Something like (project utils format)?
(define (format-source source)
  (format #f "~a:~a:~a"
          (or (assq-ref source 'filename) "<unknown-file>")
          (or (false-if-exception (1+ (assq-ref source 'line))) "?")
          (or (assq-ref source 'column) "?")))

;;; Execute PROGRAM with ARGUMENTS in a subprocess.
;;;
;;; By default the OUTPUT and ERROR will be set to `(current-output-port)' and
;;; `(current-error-port)' respectively.
;;;
;;; INPUT if provided must be a port to read from.  Bytes from INPUT will be
;;; send to the process stdin.
;;;
;;; Return the exit status of the subprocess when it has terminated.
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

;;; Apply ARGS to PROCEDURE, which can be private, defined in MODULE.  This is
;;; done in a subprocess and the exit status of it is returned.
(define-syntax apply-in-subprocess
  (lambda (x)
    (syntax-case x ()
      ((_ module procedure args)
       (identifier? #'procedure)
       #'(%apply-in-subprocess
          (current-source-location)
          (quote module)
          (quote procedure)
          args)))))

;;; This procedure is Linux specific by its usage of /proc/self/exe.
;;;
;;; It will also not work on environment where the `proc' filesystem is not
;;; mounted.
;;;
;;; Unfortunatelly it is not sufficient to simply use `(car
;;; (program-arguments))' because the program could had been executed using a
;;; wrapper script.
(define (%apply-in-subprocess origin module-name procedure-symbol args)
  (let* ((module (resolve-module module-name))
         (procedure (and (module-bound? module procedure-symbol)
                         (module-ref module procedure-symbol))))
    (if procedure
        (call-with-input-string (format #f "~s" args)
          (lambda (input)
            (popen (readlink "/proc/self/exe")
                   (append
                    (append-map (cut list "-L" <>) %load-path)
                    (list
                     "-c"
                     (format #f "(apply (@@ ~a ~a) (read))"
                             module-name procedure-symbol)))
                   #:input input)))
        (raise-exception
         (make-exception
          (make-programming-error)
          (make-exception-with-origin (format-source origin))
          (make-exception-with-irritants (list module procedure-symbol))
          (make-exception-with-message
           "Could not find procedure in module"))))))
