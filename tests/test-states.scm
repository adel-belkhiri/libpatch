(define-module (tests test-states)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(test-begin "patch_states" 22)

(test-before-init patch:states 0)

(define patch/scm-gc
  (make-libguile-patch "scm_gc"))

(test-eq "PATCH_ERR_BAD_REF"
  'success
  (patch:address
   (const #f)
   (match-lambda
     ((error)
      (and (= (patch:error-code error) ffi:PATCH_ERR_BAD_REF) 'success)))
   (1+ patch/scm-gc)))

(test-assert "PATCH_NOP"
  (= ffi:PATCH_NOP (ffi:patch-states patch/scm-gc
                                     %null-pointer
                                     %null-pointer
                                     %null-pointer)))

(test-eq "- - - default-> 0 0 0"
  'success
  (patch:states
   (lambda (current next last)
     (and
      (= 0 current)
      (= 0 next)
      (= 0 last)
      'success))
   (lambda (errors)
     (patch:print-errors "states" errors))
   patch/scm-gc))

(test-eq "0 0 0 disable-> 0 0 0"
  'success
  (patch:disable
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_NOP)
          (patch:states
           (lambda (current next last)
             (and
              (= 0 current)
              (= 0 next)
              (= 0 last)
              'success))
           (lambda (errors)
             (patch:print-errors "states" errors))
           patch/scm-gc)
          (patch:print-errors "disable" (list error)))))
   patch/scm-gc))

(test-eq "0 0 0 commit->  0 0 0"
  'success
  (patch:commit
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 0 current)
         (= 0 next)
         (= 0 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "commit" errors))))

(test-eq "0 0 0 enable->  0 1 0"
  'success
  (patch:enable
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 0 current)
         (= 1 next)
         (= 0 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "enable" errors))
   patch/scm-gc))

(test-eq "0 1 0 enable->  0 1 0"
  'success
  (patch:enable
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_NOP)
          (patch:states
           (lambda (current next last)
             (and
              (= 0 current)
              (= 1 next)
              (= 0 last)
              'success))
           (lambda (errors)
             (patch:print-errors "states" errors))
           patch/scm-gc)
          (patch:print-errors "enable" (list error)))))
   patch/scm-gc))

(test-eq "0 1 0 disable-> 0 0 0"
  'success
  (patch:disable
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 0 current)
         (= 0 next)
         (= 0 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "disable" errors))
   patch/scm-gc))

(test-eq "0 1 0 commit->  1 1 0"
  'success
  (patch:enable
   (lambda ()
     (patch:commit
      (lambda ()
        (patch:states
         (lambda (current next last)
           (and
            (= 1 current)
            (= 1 next)
            (= 0 last)
            'success))
         (lambda (errors)
           (patch:print-errors "states" errors))
         patch/scm-gc))
      (lambda (errors)
        (patch:print-errors "commit" errors))))
   (lambda error
     (patch:print-errors "enable" errors))
   patch/scm-gc))

(test-eq "1 1 0 enable->  1 1 0"
  'success
  (patch:enable
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_NOP)
          (patch:states
           (lambda (current next last)
             (and
              (= 1 current)
              (= 1 next)
              (= 0 last)
              'success))
           (lambda (errors)
             (patch:print-errors "states" errors))
           patch/scm-gc)
          (patch:print-errors "enable" (list error)))))
   patch/scm-gc))

(test-eq "1 1 0 commit->  1 1 0"
  'success
  (patch:commit
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 1 current)
         (= 1 next)
         (= 0 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "commit" errors))))

(test-eq "1 1 0 disable-> 1 0 0"
  'success
  (patch:disable
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 1 current)
         (= 0 next)
         (= 0 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "disable" errors))
   patch/scm-gc))

(test-eq "1 0 0 disable-> 1 0 0"
  'success
  (patch:disable
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_NOP)
          (patch:states
           (lambda (current next last)
             (and
              (= 1 current)
              (= 0 next)
              (= 0 last)
              'success))
           (lambda (errors)
             (patch:print-errors "states" errors))
           patch/scm-gc)
          (patch:print-errors "disable" (list error)))))
   patch/scm-gc))

(test-eq "1 0 0 enable->  1 1 0"
  'success
  (patch:enable
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 1 current)
         (= 1 next)
         (= 0 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "disable" errors))
   patch/scm-gc))

(test-eq "1 0 0 commit->  0 0 1"
  'success
  (patch:disable
   (lambda ()
     (patch:commit
      (lambda ()
        (patch:states
         (lambda (current next last)
           (and
            (= 0 current)
            (= 0 next)
            (= 1 last)
            'success))
         (lambda (errors)
           (patch:print-errors "states" errors))
         patch/scm-gc))
      (lambda (errors)
        (patch:print-errors "commit" errors))))
   (lambda (errors)
     (patch:print-errors "disable" errors))
   patch/scm-gc))

(test-eq "0 0 1 disable-> 0 0 1"
  'success
  (patch:disable
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_NOP)
          (patch:states
           (lambda (current next last)
             (and
              (= 0 current)
              (= 0 next)
              (= 1 last)
              'success))
           (lambda (errors)
             (patch:print-errors "states" errors))
           patch/scm-gc)
          (patch:print-errors "disable" (list error)))))
   patch/scm-gc))

(test-eq "0 0 1 commit->  0 0 1"
  'success
  (patch:commit
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 0 current)
         (= 0 next)
         (= 1 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "disable" errors))))

(test-eq "0 0 1 enable->  0 1 1"
  'success
  (patch:enable
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 0 current)
         (= 1 next)
         (= 1 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "disable" errors))
   patch/scm-gc))

(test-eq "0 1 1 enable->  0 1 1"
  'success
  (patch:enable
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_NOP)
          (patch:states
           (lambda (current next last)
             (and
              (= 0 current)
              (= 1 next)
              (= 1 last)
              'success))
           (lambda (errors)
             (patch:print-errors "states" errors))
           patch/scm-gc)
          (patch:print-errors "enable" (list error)))))
   patch/scm-gc))

(test-eq "0 1 1 disable-> 0 0 1"
  'success
  (patch:disable
   (lambda ()
     (patch:states
      (lambda (current next last)
        (and
         (= 0 current)
         (= 0 next)
         (= 1 last)
         'success))
      (lambda (errors)
        (patch:print-errors "states" errors))
      patch/scm-gc))
   (lambda (errors)
     (patch:print-errors "disable" errors))
   patch/scm-gc))

(test-eq "0 1 1 commit->  1 1 0"
  'success
  (patch:enable
   (lambda ()
     (patch:commit
      (lambda ()
        (patch:states
         (lambda (current next last)
           (and
            (= 1 current)
            (= 1 next)
            (= 0 last)
            'success))
         (lambda (errors)
           (patch:print-errors "states" errors))
         patch/scm-gc))
      (lambda (errors)
        (patch:print-errors "commit" errors))))
   (lambda (errors)
     (patch:print-errors "enable" errors))
   patch/scm-gc))

(test-end "patch_states")
