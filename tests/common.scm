(define-module (tests common)
  #:use-module (ice-9 match)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:export (arch
            ensure-patch-states
            eval-in-subprocess
            emit-success-result
            make-libguile-patch
            test-before-init))

(define arch
  (string->symbol (utsname:machine (uname))))

(define-syntax-rule (eval-in-subprocess expr ...)
  (let ((cpid (primitive-fork)))
    (cond
     ((= 0 cpid)
      (let ((ret #f))
        (dynamic-wind
          (const #t)
          (lambda ()
            (set! ret ((lambda () expr ...))))
          (lambda () (primitive-_exit
                 (if ret EXIT_SUCCESS EXIT_FAILURE))))))
     (else
      (match (waitpid cpid)
        ((_ . exit-val)
         (and=> (status:exit-val exit-val)
                (cut = <> EXIT_SUCCESS))))))))

(define-syntax-rule (test-before-init proc args ...)
  (begin
    (test-assert "Before initialization"
      (eval-in-subprocess
       (proc
        (const #f)
        (match-lambda
          ((error)
           (= (patch:error-code error) ffi:PATCH_ERR_INIT)))
        args ...)))
    (patch:init
     (const #t)
     (lambda (errors)
       (throw 'failed-to-init errors)))))

(define (emit-success-result status)
  (match (list (status:exit-val status)
               (status:term-sig status)
               (status:stop-sig status))
    ((err #f #f)
     (format #t "Exit value: ~a\n" err)
     (= err EXIT_SUCCESS))
    ((#f sig #f)
     (format #t "Terminate signal: ~a\n" sig)
     #f)
    ((#f #f stop)
     (format #t "Stop signal: ~a\n" stop)
     #f)))

(define* (make-libguile-patch symbol
                              #:key
                              (exec-model (patch:make-exec-model-probe
                                           (const #t))))
  (patch:resolve
   (lambda (function-address function-size)
     (patch:make
      identity
      (lambda (errors results)
        (patch:print-errors "make" errors)
        (patch:print-results results)
        (exit #f))
      (patch:make-range-location function-address
                                 (+ function-address function-size)
                                 'forward 'first)
      exec-model
      #:patch? #t))
   (lambda (errors)
     (patch:print-errors "resolve" errors)
     (exit #f))
   symbol
   #:module "libguile*"))

(define (ensure-patch-states patch
                             desired-current
                             desired-next
                             desired-last)
  (patch:states
   (lambda (current next last)
     (unless (and
              (= current desired-current)
              (= next desired-next)
              (= last desired-last))
       (raise-exception
        (make-exception
         (make-exception-with-irritants (list
                                         (list desired-current
                                               desired-next
                                               desired-last)
                                         (list current
                                               next
                                               last)
                                         patch))
         (make-exception-with-message
          "Patch is not in wanted states")))))
   (lambda (errors)
     (patch:print-errors "states" errors)
     (exit #f))
   patch))
