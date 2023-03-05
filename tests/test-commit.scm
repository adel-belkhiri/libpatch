(define-module (tests test-commit)
  #:use-module (ice-9 exceptions)
  #:use-module (libpatch patch)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (tests common))

;;; Value that will be toggle by our probe.
(define capture-probe (make-parameter #f))

;;; Trigger our probe.
(define (trigger-probe)
  (patch-me 0))

(define* (queue% type
                 #:key
                 fentry?
                 post-probe?
                 (target default-target)
                 (handler null-handler))
  (apply queue
         (list type
               handler
               target
               #:post-probe? post-probe?
               #:fentry? fentry?)))

(define (bad-commit? queue-command)
  (let ((cookie (queue-command)))
    (guard
        (exn
         ((patch-exception? exn)
          (let ((result (vector-ref (exception-irritants exn) 0)))
            (match result
              ((data kookie error)
               (= cookie kookie))
              (_ #f))))
         (else (raise-exception exn)))
      (commit)
      #f)))

(define (good-commit? queue-command)
  (guard (exn ((patch-exception? exn)
               (for-each (lambda (result)
                           (format (current-error-port)
                                   "Error: ~a\n" result))
                         (vector->list (exception-irritants exn)))
               #f)
              (else (raise-exception exn)))
    (begin
      (queue-command)
      (commit)
      #t)))

(define* (patches! targets
                   #:optional (trigger trigger-probe)
                   #:key
                   fentry?
                   (post-handler %null-pointer)
                   (expected-hit (length targets)))
  (parameterize ((capture-probe 0))
    (let ((handler
           (procedure->pointer
            void
            (lambda (ctx)
              (capture-probe
               (1+ (capture-probe))))
            (list '*))))
      (and
       (fold (cut and <> <>) #t
             (map (lambda (target)
                    (queue% 'install
                            #:fentry? fentry?
                            #:target target
                            #:handler handler))
                  targets))
       (good-commit? (const #f))
       (let ((before-probe (capture-probe)))
         (trigger)
         (let ((after-probe (capture-probe)))
           ;; We uninstall in random order for better coverage.
           (for-each (cut queue% 'uninstall #:target <> #:fentry? fentry?)
                     (shuffle targets))
           (commit)
           (and (= 0 before-probe)
                (= expected-hit
                   after-probe))))))))

(define* (patch! #:key
                 fentry?
                 (target default-target)
                 (trigger trigger-probe)
                 (expected-hit 1))
  (patches! (list target) trigger
            #:fentry? fentry?
            #:expected-hit expected-hit))

(define valid-targets
  (case arch
    ((x86_64) '("patch_me_relative_call"
                "patch_me_relative_jump"
                "patch_me_relative_jump_cond"
                "patch_me_relative_mov"
                "patch_me_redundant_mov"
                "patch_me_relative_push"
                "patch_me_relative_cmp"))
    (else '())))

(test-begin "Commiting operations")

(unless (eq? arch 'x86_64) (test-skip "x86_64"))
(test-group "x86_64"

  (test-assert "Patch fit"
    (patch!))

  (test-assert "Can't patch at endbr64"
    (not (patch! #:target (list "patch_me" 0))))

  (for-each (lambda (target)
              (test-assert (string-append "Patch " target)
                (patch! #:target (libtest-addr target))))
            valid-targets)

  (for-each
   (lambda (name)
     (test-assert name
       (patch! #:target (libtest-addr (string-append "patch_me_" name))
               #:expected-hit #x10)))
   '("loopne"
     "loope"
     "loop"
     "jrcxz"))

  (test-assert "patch-leaf"
    (letrec ((cnt 0)
             (handler (procedure->pointer void
                                          (lambda _ (set! cnt (1+ cnt)))
                                          (list '*)))
             (target (libtest-addr "patch_me_leaf_jump")))
      (and
       (good-commit? (lambda ()
                       (queue% 'install
                               #:target target
                               #:handler handler
                               #:post-probe? #t)))
       (patch-me-leaf 0)
       (good-commit? (lambda () (queue% 'uninstall #:target target)))
       (= cnt 2)))))

(test-group "All architecture"

  (test-assert "Empty commit"
    (commit))

  (test-assert "Uninstalling a not installed patch"
    (bad-commit? (lambda () (queue% 'uninstall))))

  (test-assert "Installing and removing a patch"
    (and
     (good-commit? (lambda () (queue% 'install)))
     (good-commit? (lambda () (queue% 'uninstall)))))

  (test-assert "Patch fentry"
    (patch!
     #:fentry? #t
     #:expected-hit 2
     #:target (libtest-addr "patch_me")))

  (test-assert "Patch with post-probe"
    (letrec ((cnt 0)
             (handler (procedure->pointer void
                                          (lambda _ (set! cnt (1+ cnt)))
                                          (list '*))))
      (and
       (good-commit? (lambda ()
                       (queue% 'install
                               #:handler handler
                               #:post-probe? #t)))
       (trigger-probe)
       (good-commit? (lambda () (queue% 'uninstall)))
       (= cnt 2))))

  ;; We do this multiple time while shuffling the valid targets for better
  ;; coverage.
  (test-group "Install multiple patches"
    (repeat 10
      (test-assert "Multiple patches"
        (patches! (map (lambda (target)
                         (libtest-addr target))
                       (shuffle valid-targets))))))

  (test-assert "Uninstall of failed installed"
    (and
     (bad-commit? (lambda ()
                    (queue% 'install
                            #:target (libtest-addr "patch_me_impossible"))))
     (bad-commit? (lambda ()
                    (queue% 'uninstall
                            #:target (libtest-addr "patch_me_impossible"))))))

  (test-assert "Double install"
    (and
     (bad-commit? (lambda ()
                    (queue% 'install)
                    (queue% 'install)))
     (good-commit? (lambda ()
                     (queue% 'uninstall)))))

  (test-assert "Double uninstall"
    (and
     (good-commit? (lambda () (queue% 'install)))
     (bad-commit? (lambda ()
                    (queue% 'uninstall)
                    (queue% 'uninstall)))))

  (test-assert "Can't patch where a patch is"
    (and
     (good-commit? (lambda () (queue% 'install)))
     (bad-commit? (lambda () (queue% 'install))))))

(test-end "Commiting operations")

(fini)
