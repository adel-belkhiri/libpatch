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

(define* (queue% op
                 #:key
                 (target default-target)
                 (handler (list %null-pointer %null-pointer)))
  (apply queue (append (cons op target) handler)))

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
    (and
     (fold (cut and <> <>) #t
           (map (lambda (target)
                  (queue% 'install
                             #:target target
                             #:handler
                             (list
                              (procedure->pointer
                               void
                               (lambda (ctx)
                                 (capture-probe
                                  (1+ (capture-probe))))
                               (list '*))
                              %null-pointer)))
                targets))
     (good-commit? (const #f))
     (let ((before-probe (capture-probe)))
       (trigger)
       (let ((after-probe (capture-probe)))
         (for-each (cut queue% 'uninstall #:target <>) targets)
         (commit)
         (and (= 0 before-probe)
              (= (length targets)
                 after-probe)))))))

(define* (patch! #:key
                 (target default-target)
                 (trigger trigger-probe))
  (patches! (list target) trigger))

(test-begin "Commiting operations")

(unless (eq? arch 'x86_64) (test-skip "x86_64"))
(test-group "x86_64"

  (test-assert "Try to patch too small instruction"
    (not (patch! #:target
                 (list (string->pointer "patch_me")
                       x86-64/too-small))))

  (test-assert "Patch fit"
    (patch!))

  (test-assert "Patch fit relative call"
    (patch! #:target
            (list (string->pointer "patch_me")
                  x86-64/fit-relative-call)))

  (test-assert "Patch fit relative jump"
    (patch! #:target
            (list (string->pointer "patch_me")
                  x86-64/fit-relative-jump)))

  (test-assert "Patch fit relative jump conditional"
    (patch! #:target
            (list (string->pointer "patch_me")
                  x86-64/fit-relative-jump-cond)))

  (test-assert "Patch fit relative mov"
    (patch! #:target
            (list (string->pointer "patch_me")
                  x86-64/fit-relative-mov)))

  (test-assert "Patch fit relative push"
    (patch! #:target
            (list (string->pointer "patch_me")
                  x86-64/fit-relative-push)))

  (test-assert "Patch fit relative cmp"
    (patch! #:target
            (list (string->pointer "patch_me")
                  x86-64/fit-relative-cmp))))

(test-group "All architecture"

  (test-assert "Empty commit"
    (commit))

  (test-assert "Uninstalling a not installed patch"
    (bad-commit? (lambda () (queue% 'uninstall))))

  (test-assert "Installing and removing a patch"
    (and
     (good-commit? (lambda () (queue% 'install)))
     (good-commit? (lambda () (queue% 'uninstall)))))

  (test-assert "Install multiple patches"
    (patches! valid-targets))

  (test-assert "Can't patch where a patch is"
    (and
     (good-commit? (lambda () (queue% 'install)))
   (bad-commit? (lambda () (queue% 'install))))))

(test-end "Commiting operations")

(fini)
