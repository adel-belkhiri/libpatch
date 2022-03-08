(include "common.scm")

(test-begin "Commiting operations")

;;; Big hack that can fail depending on what's the first instruction of
;;; patch_init().  However, this allows us to have a reachabled generic
;;; trampoline.  For example, all of these tests are not working in release mode
;;; (> O0).  We probably want to make a small `hello` program for testing
;;; instead.
(define trampoline
  (let ([addr
         (pointer-address (foreign-library-pointer
                           "libpatch" "patch_init"))])
    (add-trampoline/generic addr)
    addr))

;;; Value that will be toggle by our probe.
(define capture-probe (make-parameter #f))

;;; Trigger our probe.
(define (trigger-probe)
  ((@@ (libpatch ffi) trampoline-size/generic)
   (make-c-struct (list size_t) (list 0))))

;;; Target where to install our probe.
(define default-target
  (list (string->pointer "patch_generic_trampoline_size") 5))

(define* (queue% op
                 #:key
                 (target default-target)
                 (handler (list %null-pointer %null-pointer)))
  (apply queue (append (cons op target) handler)))

(define (bad-commit? queue-command)
  (let ([cookie (queue-command)])
    (guard
        (exn
         [(patch-exception? exn)
          (= cookie (car (vector-ref (exception-irritants exn) 0)))]
         [else #f])
      (commit)
      #f)))

(define (good-commit? queue-command)
  (guard (exn (else #f))
    (begin
      (queue-command)
      (commit)
      #t)))

(test-assert "Empty commit"
  (commit))

(test-assert "Uninstalling a not installed patch"
  (bad-commit? (lambda () (queue% 'uninstall))))

(test-assert "Installing and removing apatch"
  (and
   (good-commit? (lambda () (queue% 'install)))
   (good-commit? (lambda () (queue% 'uninstall)))))

(test-assert "Try to patch too small instruction"
  (bad-commit?
   (lambda ()
     (queue% 'install
             #:target
             `(,(string->pointer "patch_generic_trampoline_size") 1)))))

(test-assert "Running a patch"
  (parameterize ([capture-probe #f])
    (and
     (good-commit?
      (lambda ()
        (queue% 'install
                #:handler
                (list
                 (procedure->pointer void
                                     (lambda (ctx)
                                       (capture-probe (not (capture-probe))))
                                     (list '*))
                 %null-pointer))))
     (let ([before-probe (capture-probe)])
       (trigger-probe)
       (let ([after-probe (capture-probe)])
         (trigger-probe)
         (queue% 'uninstall)
         (commit)
         (trigger-probe)
         (and (not before-probe)
              after-probe
              (not (capture-probe))))))))

(test-assert "Can't patch where a patch is"
  (and
   (good-commit? (lambda () (queue% 'install)))
   (bad-commit? (lambda () (queue% 'install)))))

(fini)

(test-end "Commiting operations")
