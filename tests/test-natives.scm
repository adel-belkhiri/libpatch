(define-module (tests test-natives)
  #:use-module (ice-9 ftw)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64))

(define (success? status)
  (= 0 (or (status:exit-val status)
           (status:term-sig status))))

(define (run-native-test test)
  (let ((status
         (system
          (format #f "./~a > ~a.log 2>&1" test test))))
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
       #f))))

(test-begin "Natives")

(chdir "tests/natives")

(for-each
 (lambda (native) (test-assert native (run-native-test native)))
 (scandir "." (lambda (filename)
                (and (access? filename X_OK)
                     (eq? 'regular (stat:type (stat filename)))))))

(test-end "Natives")
