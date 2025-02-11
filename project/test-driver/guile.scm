(define-module (project test-driver guile)
  #:use-module (ice-9 match)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 format)
  #:use-module (ice-9 pretty-print)
  #:use-module (project debugging backtrace)
  #:use-module (project popen)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:export (run-test))

;;;; test-driver.scm - Guile test driver for Automake testsuite harness

;;; Copyright © 2015, 2016 Mathieu Lirzin <mthl@gnu.org>
;;; Copyright © 2019 Alex Sassmannshausen <alex@pompo.co>
;;;
;;; This program is free software; you can redistribute it and/or modify it
;;; under the terms of the GNU General Public License as published by
;;; the Free Software Foundation; either version 3 of the License, or (at
;;; your option) any later version.
;;;
;;; This program is distributed in the hope that it will be useful, but
;;; WITHOUT ANY WARRANTY; without even the implied warranty of
;;; MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
;;; GNU General Public License for more details.
;;;
;;; You should have received a copy of the GNU General Public License
;;; along with this program.  If not, see <http://www.gnu.org/licenses/>.

;;;; Commentary:
;;;
;;; This script provides a Guile test driver using the SRFI-64 Scheme API for
;;; test suites.  SRFI-64 is distributed with Guile since version 2.0.9.
;;;
;;; This script is a lightly modified version of the orignal written by
;;; Matthieu Lirzin.  The changes make it suitable for use as part of the
;;; guile-hall infrastructure.
;;;
;;;; Code:



(define* (test-display field value  #:optional (port (current-output-port))
                       #:key pretty?)
  "Display 'FIELD: VALUE\n' on PORT."
  (if pretty?
      (begin
        (format port "~A:~%" field)
        (pretty-print value port #:per-line-prefix "+ "))
      (format port "~A: ~S~%" field value)))

(define* (result->string symbol #:key colorize?)
  "Return SYMBOL as an upper case string.  Use colors when COLORIZE is #t."
  (let ((result (string-upcase (symbol->string symbol))))
    (if colorize?
        (string-append (case symbol
                         ((pass)       "[0;32m")  ;green
                         ((xfail)      "[1;32m")  ;light green
                         ((skip)       "[1;34m")  ;blue
                         ((fail xpass) "[0;31m")  ;red
                         ((error)      "[0;35m")) ;magenta
                       result
                       "[m")          ;no color
        result)))

(define* (test-runner-gnu test-name #:key colorize? brief? out-port trs-port #:allow-other-keys)
  "Return an custom SRFI-64 test runner.  TEST-NAME is a string specifying the
file name of the current the test.  COLORIZE? specifies whether to use colors,
and BRIEF?, well, you know.  OUT-PORT and TRS-PORT must be output ports.  The
current output port is supposed to be redirected to a '.log' file."

  (define (test-on-test-begin-gnu runner)
    ;; Procedure called at the start of an individual test case, before the
    ;; test expression (and expected value) are evaluated.
    (let ((result (cute assq-ref (test-result-alist runner) <>)))
      (format #t "test-name: ~A~%" (result 'test-name))
      (format #t "location: ~A~%"
              (string-append (result 'source-file) ":"
                             (number->string (result 'source-line))))
      (test-display "source" (result 'source-form) #:pretty? #t)))

  (define (test-on-test-end-gnu runner)
    ;; Procedure called at the end of an individual test case, when the result
    ;; of the test is available.
    (let* ((results (test-result-alist runner))
           (result? (cut assq <> results))
           (result  (cut assq-ref results <>)))
      (unless brief?
        ;; Display the result of each test case on the console.
        (format out-port "~A: ~A - ~A: ~A~%"
                (result->string (test-result-kind runner) #:colorize? colorize?)
                (basename test-name)
                (test-runner-group-path runner)
                (test-runner-test-name runner)))
      (when (result? 'expected-value)
        (test-display "expected-value" (result 'expected-value)))
      (when (result? 'expected-error)
        (test-display "expected-error" (result 'expected-error) #:pretty? #t))
      (when (result? 'actual-value)
        (test-display "actual-value" (result 'actual-value)))
      (when (result? 'actual-error)
        (test-display "actual-error" (result 'actual-error) #:pretty? #t))
      (format #t "result: ~a~%" (result->string (result 'result-kind)))
      (newline)
      (format trs-port ":test-result: ~A ~A~%"
              (result->string (test-result-kind runner))
              (test-runner-test-name runner))))

  (define (test-on-group-end-gnu runner)
    ;; Procedure called by a 'test-end', including at the end of a test-group.
    (let ((fail (or (positive? (test-runner-fail-count runner))
                    (positive? (test-runner-xpass-count runner))))
          (skip (or (positive? (test-runner-skip-count runner))
                    (positive? (test-runner-xfail-count runner)))))
      ;; XXX: The global results need some refinements for XPASS.
      (format trs-port ":global-test-result: ~A~%"
              (if fail "FAIL" (if skip "SKIP" "PASS")))
      (format trs-port ":recheck: ~A~%"
              (if fail "yes" "no"))
      (format trs-port ":copy-in-global-log: ~A~%"
              (if (or fail skip) "yes" "no"))
      (when brief?
        ;; Display the global test group result on the console.
        (format out-port "~A: ~A~%"
                (result->string (if fail 'fail (if skip 'skip 'pass))
                                #:colorize? colorize?)
                test-name))
      #f))

  (define (test-on-bad-count-gnu runner actual-count expected-count)
    (raise-exception
     (make-exception
      (make-exception-with-origin
       (test-runner-group-path runner))
      (make-exception-with-irritants
       `((expected-count . ,expected-count)
         (actual-count . ,actual-count)))
      (make-exception-with-message
       "Count of tests ran mismatching expected count"))))

  (let ((runner (test-runner-null)))
    (test-runner-on-test-begin! runner test-on-test-begin-gnu)
    (test-runner-on-test-end! runner test-on-test-end-gnu)
    (test-runner-on-group-end! runner test-on-group-end-gnu)
    (test-runner-on-bad-end-name! runner test-on-bad-end-name-simple)
    (test-runner-on-bad-count! runner test-on-bad-count-gnu)
    runner))

(define (should-colorize?)
  (and
   (not (getenv "NO_COLOR"))
   (isatty? (current-output-port))))

(define (setup-test-environment environment)

  ;; Reset any all signal handlers.
  (restore-signals)

  (for-each putenv environment))

;;;
;;; Entry point.
;;;
(define* (%run-test test-name
                    #:key
                    (environment '())
                    (brief? #f)
                    (colorize? (should-colorize?))
                    (log-file "")
                    (trs-file "")
                    #:rest rest)

  (setup-test-environment environment)

  (let ((log (open-file log-file "w0"))
        (trs (open-file trs-file "wl"))
        (out (duplicate-port (current-output-port) "wl")))
    (redirect-port log (current-output-port))
    (redirect-port log (current-warning-port))
    (redirect-port log (current-error-port))

    (define runner
      (test-runner-gnu test-name
                       #:brief? brief?
                       #:colorize? colorize?
                       #:out-port out
                       #:trs-port trs))

    (test-with-runner runner
      (with-exception-handler
          (lambda (exn)
            (format out "~A: ~A~%"
                    (result->string
                     'error
                     #:colorize? colorize?)
                    test-name)
            (false-if-exception
             (let ((stack (make-stack #t 3)))
               (print-exception log (stack-ref stack 0)
                                (exception-kind exn)
                                (exception-args exn))
               (print-backtrace stack
                                #:port log
                                #:until %run-test)))
            (flush-all-ports)
            (primitive-exit EXIT_FAILURE))
        (lambda () (load-from-path test-name))))

    (close-port log)
    (close-port trs)
    (close-port out)
    (if (zero? (test-runner-fail-count runner))
        EXIT_SUCCESS
        EXIT_FAILURE)))

;; The tests ought to be ran in another process because of possible crashing.
;; This is moslty due to segfaults in FFI.
;;
;; Since it is possible that Guile has spawned multiple threads, it is unsafe to
;; use `primitive-fork' to then call `%run-test'.  Instead, create an entirely
;; new process using `popen' and pass the arguments to apply as an input to
;; read.
(define (run-test . args)
  (call-with-input-string (format #f "~s" args)
    (lambda (input)
      (popen (readlink "/proc/self/exe")
             (append
              (append-map (cut list "-L" <>) %load-path)
              (list
               "-c"
               "(apply (@@ (project test-driver guile) %run-test) (read))"))
             #:input input))))
