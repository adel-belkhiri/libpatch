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

;;; Target where to install our probe.
(define default-target
  (list (string->pointer "patch_me") patch-me/fit))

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

(define* (patch! #:key (target default-target))
  (parameterize ((capture-probe #f))
    (and
     (good-commit?
      (lambda ()
        (queue% 'install
                #:target target
                #:handler
                (list
                 (procedure->pointer
                  void
                  (lambda (ctx)
                    (capture-probe (not (capture-probe))))
                  (list '*))
                 %null-pointer))))
     (let ((before-probe (capture-probe)))
       (trigger-probe)
       (let ((after-probe (capture-probe)))
         (trigger-probe)
         (queue% 'uninstall)
         (commit)
         (trigger-probe)
         (and (not before-probe)
              after-probe
              (not (capture-probe))))))))

(test-begin "Commiting operations")

(test-assert "Empty commit"
  (commit))

(test-assert "Uninstalling a not installed patch"
  (bad-commit? (lambda () (queue% 'uninstall))))

(test-assert "Installing and removing a patch"
  (and
   (good-commit? (lambda () (queue% 'install)))
   (good-commit? (lambda () (queue% 'uninstall)))))

(unless patch-me/too-small (test-skip 1))
(test-assert "Try to patch too small instruction"
  (not (patch! #:target
               (list (string->pointer "patch_me") patch-me/too-small))))

(unless patch-me/fit (test-skip 1))
(test-assert "Patch fit"
  (patch!))

(unless patch-me/fit-relative (test-skip 1))
(test-assert "Patch fit relative"
  (patch! #:target
          (list (string->pointer "patch_me") patch-me/fit-relative)))

(test-assert "Can't patch where a patch is"
  (and
   (good-commit? (lambda () (queue% 'install)))
   (bad-commit? (lambda () (queue% 'install)))))

(fini)

(test-end "Commiting operations")
