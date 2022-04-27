(use-modules
 (ice-9 ftw)
 (srfi srfi-26)
 (srfi srfi-64))

(define (success? status)
  (= 0 (or (status:exit-val status)
           (status:term-sig status))))

(test-begin "Examples")

(chdir "examples")

(for-each
 (lambda (example)
   (test-assert example
     (success?
      (system
       (format #f "./~a > ~a.log 2>&1" example example)))))
 (scandir "." (lambda (filename)
                (and (access? filename X_OK)
                     (eq? 'regular (stat:type (stat filename)))))))

(test-end "Examples")
