(include "common.scm")

(define trampoline
  (let ((addr (libtest-addr "i_am_generic_trampoline")))
    (add-trampoline/generic addr)
    addr))

;;; Value that will be toggle by our probe.
(define capture-probe (make-parameter #f))

;;; Trigger our probe.
(define (trigger-probe)
  (patch-me 0))

(define* (queue% type
                 #:key
                 (target default-target)
                 (handler %null-pointer))
  (apply queue (list type handler target)))

(define (bad-commit? queue-command)
  (let ((cookie (queue-command)))
    (guard
        (exn
         ((patch-exception? exn)
          (= cookie (car (vector-ref (exception-irritants exn) 0))))
         (else #f))
      (commit)
      #f)))

(define (good-commit? queue-command)
  (guard (exn (else #f))
    (begin
      (queue-command)
      (commit)
      #t)))

(define* (patches! targets #:optional (trigger trigger-probe))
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
                            #:target target
                            #:handler handler))
                  targets))
       (good-commit? (const #f))
       (let ((before-probe (capture-probe)))
         (trigger)
         (let ((after-probe (capture-probe)))
           ;; We uninstall in random order for better coverage.
           (for-each (cut queue% 'uninstall #:target <>)
                     (shuffle targets))
           (commit)
           (and (= 0 before-probe)
                (= (length targets)
                   after-probe))))))))

(define* (patch! #:key
                 (target default-target)
                 (trigger trigger-probe))
  (patches! (list target) trigger))

(define valid-targets
  (case arch
    ((x86_64) '("patch_me_relative_call"
                "patch_me_relative_jump"
                "patch_me_relative_jump_cond"
                "patch_me_relative_mov"
                "patch_me_relative_push"
                "patch_me_relative_cmp"))
    (else '())))

(test-begin "Commiting operations")

(unless (eq? arch 'x86_64) (test-skip "x86_64"))
(test-group "x86_64"

  (test-assert "Try to patch too small instruction"
    (not (patch! #:target
                 (list (libtest-addr "patch_me")
                       (libtest-addr "patch_me_too_small")))))

  (test-assert "Patch fit"
    (patch!))

  (let ((fn (libtest-addr "patch_me")))
    (for-each (lambda (target)
                (test-assert (string-append "Patch " target)
                  (patch! #:target (list fn (libtest-addr target)))))
              valid-targets))

  (test-assert "patch-leaf"
    (patch! #:target (list (libtest-addr "patch_me_leaf")
                           (libtest-addr "patch_me_leaf_jump"))
            #:trigger (lambda () (patch-me-leaf 0)))))

(test-group "All architecture"

  (test-assert "Empty commit"
    (commit))

  (test-assert "Uninstalling a not installed patch"
    (bad-commit? (lambda () (queue% 'uninstall))))

  (test-assert "Installing and removing a patch"
    (and
     (good-commit? (lambda () (queue% 'install)))
     (good-commit? (lambda () (queue% 'uninstall)))))

  ;; We do this multiple time while shuffling the valid targets for better
  ;; coverage.
  (test-group "Install multiple patches"
    (repeat 10
      (test-assert
        (let ((fn (libtest-addr "patch_me")))
          (patches! (map (lambda (target)
                           (list fn (libtest-addr target)))
                         (shuffle valid-targets)))))))

  (test-assert "Can't patch where a patch is"
    (and
     (good-commit? (lambda () (queue% 'install)))
     (bad-commit? (lambda () (queue% 'install))))))

(test-end "Commiting operations")

(fini)
