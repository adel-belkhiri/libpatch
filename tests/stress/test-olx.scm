(include "../common.scm")

(use-modules
 (ice-9 atomic)
 (ice-9 threads))

(define cnd (make-condition-variable))
(define mtx (make-mutex))
(define duration (* 60 5))
(define continue? (make-atomic-box #t))

(define hit-cnt (make-atomic-box 0))
(define patch-hit-cnt (make-atomic-box 0))
(define patch-post-hit-cnt (make-atomic-box 0))

(define (atomic-box-fetch-and-apply! box op value)
  (let ((old (atomic-box-ref box)))
    (if (eq? old
             (atomic-box-compare-and-swap! box old (op old value)))
        old
        (atomic-box-fetch-and-apply! box op value))))

(define (trigger-probe)
  (atomic-box-fetch-and-apply! hit-cnt + 1)
  (patch-me 0))

(define (run-test)

  (let* ((handler (procedure->pointer
                   void (lambda _
                          (atomic-box-fetch-and-apply! patch-hit-cnt + 1))
                   (list '*)))
         (post-handler (procedure->pointer
                   void (lambda _
                          (atomic-box-fetch-and-apply! patch-post-hit-cnt + 1))
                   (list '*)))
         (patcher
          (begin-thread
           (while (atomic-box-ref continue?)
             (begin
               (queue 'install handler default-target #:post-probe post-handler)
               (commit)
               (usleep (random 100000))
               (queue 'uninstall %null-pointer default-target)
               (commit)
               (usleep (random 100000)))))))
    (let ((workers
           (repeat (* 2 (current-processor-count))
             (begin-thread
              (while (atomic-box-ref continue?)
                (begin
                  (trigger-probe)))))))
      (sleep duration)
      (atomic-box-set! continue? #f)
      (for-each (cut join-thread <>) (cons patcher workers)))
    (and
     (= (atomic-box-ref patch-hit-cnt)
        (atomic-box-ref patch-post-hit-cnt))
     (> (atomic-box-ref hit-cnt)
        (atomic-box-ref patch-hit-cnt)))))

(add-generic-trampoline!)

(test-begin "Stress OLX")

(test-assert (run-test))

(test-end "Stress OLX")

(fini)
