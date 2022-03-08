(include "common.scm")

(use-modules
 (srfi srfi-26))

(test-begin "Operation scheduling")

(define cookies '())

(define (add-cookie! cookie)
  (set! cookies (cons cookie cookies)))

(define (queue% . args)
  (apply queue (append args (list %null-pointer %null-pointer))))

(test-assert "Installing probe"
  (repeat 10
    (let ([func (string->pointer "patch_fini")]
          [func-offset 1])
      (add-cookie!
       (queue% 'install func func-offset)))))

(test-assert "Uninstalling probe"
  (repeat 10
    (let ([func (string->pointer "patch_init")]
          [func-offset 0])
      (add-cookie!
       (queue% 'uninstall func func-offset)))))

(test-assert "Canceling all operations"
  (for-each (cut cancel <>) cookies))

(test-error "Canceling none-existing operations" &patch-exception
  (for-each (cut cancel <>) cookies))

(test-error "Invalid operation type" &patch-exception
  (queue% -1 (string->pointer "patch_fini") 1))

(test-error "Instruction offset too large" &patch-exception
  ;; Hopefully this function won't get that large.
  (queue% 'install (string->pointer "patch_init") 1000000))

(test-error "Bad function" &patch-exception
  (queue% 'install (string->pointer "patch_DOES_NOT_EXIST") 0))

(test-error "No function at address" &patch-exception
  (queue% 'install 1))

(when risc? (test-skip 1))
(test-error "Address not on an instruction boundary" &patch-exception
  (let ([fn (pointer-address
             (foreign-library-pointer #f "patch_init"))])
    (let lp ([n 1])
      (queue% 'install (+ n fn))
      (lp (1+ n)))))

(fini)

(test-end "Operation scheduling")
