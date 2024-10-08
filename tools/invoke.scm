(define-module (tools invoke)
  #:use-module (ice-9 binary-ports)
  #:use-module (ice-9 control)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 match)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:use-module (rnrs bytevectors)
  #:use-module (srfi srfi-26)
  #:export (invoke
            raise-invoke-exception
            success-value
            popen)
  #:replace (system*))

;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2023 Olivier Dion <olivier-dion@proton.me>

;; Commentary:
;;
;; Process invocation routines.
;;
;; Code:

(define +the-void-port+ (%make-void-port "wr"))

(define (find-program filename)
  (or
   (false-if-exception
    (canonicalize-path filename))
   (let ((PATH (getenv "PATH")))
     (let/ec k
       (for-each
        (lambda (path)
          (and=> (false-if-exception
                  (canonicalize-path
                   (string-append path "/" filename)))
                 k))
        (string-split PATH #\:))
       (raise-exception
        (make-exception
         (make-external-error)
         (make-exception-with-origin PATH)
         (make-exception-with-irritants filename)
         (make-exception-with-message
          "Could not find filename in PATH")))))))

(define* (%invoke program argv0 args success failure
                  #:key input (environment (environ)))
  "Execute PROGRAM with ARGS and ENVIRONMENT.  On success, call SUCCESS with stdout
port of PROGRAM.  On failure, call FAILURE with full command name, status and
stderr of PROGRAM."
  ;; Guile will show a warning about primitive-fork been used in multi-threads
  ;; program.  I guess that's kind of true, but that ought to be okay since we
  ;; are going to do a execve(2).
  (parameterize ((current-warning-port +the-void-port+))
    (match (list (pipe) (pipe) (pipe))
      (((parent<=child . child=>parent)
        (child<=parent . parent=>child)
        (parent<=child-error . child-error=>parent))
       (let ((cpid (primitive-fork)))
         (if (zero? cpid)
             (dynamic-wind
               (const #t)
               (lambda ()
                 (dup2 (fileno child<=parent) 0)
                 (dup2 (fileno child=>parent) 1)
                 (dup2 (fileno child-error=>parent) 2)
                 (close-port parent<=child)
                 (close-port parent=>child)
                 (close-port parent<=child-error)
                 (apply execle program environment argv0 args))
               (lambda ()
                 (primitive-_exit 127)))
             (dynamic-wind
               (lambda ()
                 (close-port child=>parent)
                 (close-port child<=parent)
                 (close-port child-error=>parent)
                 (cond
                  ((string? input)
                   (put-string parent=>child input))
                  ((bytevector? input)
                   (put-bytevector parent=>child input))
                  ((procedure? input)
                   (input parent=>child)))
                 (close-port parent=>child))
               (lambda ()
                 (match (waitpid cpid)
                   ((_ . status)
                    (if (and=> (status:exit-val status)
                               (cut = <> EXIT_SUCCESS))
                        (success parent<=child)
                        (failure
                         (cons program args)
                         `((exit-value . ,(status:exit-val status))
                           (signal     . ,(status:term-sig status)))
                         parent<=child-error)))))
               (lambda ()
                 (close-port parent<=child)
                 (close-port parent<=child-error)))))))))

(define (invoke program . rest)
  (apply %invoke (find-program program) program rest))

(define (raise-invoke-exception command status stderr)
  (raise-exception
   (make-exception
    (make-external-error)
    (make-exception-with-origin command)
    (make-exception-with-irritants status)
    (make-exception-with-message
     (get-string-all stderr)))))

;;; boot-9.scm system* is broken because it does not restore SIGINT in the child
;;; to SIG_DFL.
(define (system* . args)
  (parameterize ((current-warning-port +the-void-port+))
    (let ((handler+flags (sigaction SIGINT)))
      (dynamic-wind
        (lambda ()
          (sigaction SIGINT SIG_IGN))
        (lambda ()
          (let ((cpid (primitive-fork)))
            (if (zero? cpid)
                (catch #t
                  (lambda ()
                    (unless (eq? SIG_IGN (car handler+flags))
                      (sigaction SIGINT SIG_DFL))
                    (dup2 (port->fdes (current-input-port)) 0)
                    (dup2 (port->fdes (current-output-port)) 1)
                    (dup2 (port->fdes (current-error-port)) 2)
                    (apply execlp (car args) args))
                  (lambda _
                    (primitive-exit EXIT_FAILURE)))
                (cdr (waitpid cpid)))))
        (lambda ()
          (sigaction SIGINT
            (car handler+flags)
            (cdr handler+flags)))))))

(define* (success-value status #:key (propagated-sigint? #t))
  (or (status:exit-val status)
      (and=> (status:term-sig status)
             (lambda (signal)
               (if (and propagated-sigint? (= signal SIGINT))
                   (raise SIGINT)
                   signal)))))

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
