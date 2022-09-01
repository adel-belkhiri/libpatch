(define-module (tests test-natives)
  #:use-module (ice-9 ftw)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64))

(define (success? status)
  (= 0 (or (status:exit-val status)
           (status:term-sig status))))

(test-begin "Natives")

(chdir "tests/natives")

(for-each
 (lambda (native)
   (test-assert native
     (success?
      (system
       (format #f "./~a > ~a.log 2>&1" native native)))))
 (scandir "." (lambda (filename)
                (and (access? filename X_OK)
                     (eq? 'regular (stat:type (stat filename)))))))

(test-end "Natives")
