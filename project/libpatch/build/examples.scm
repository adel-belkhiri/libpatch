(define-module (project libpatch build examples)
  #:use-module (project build c)
  #:use-module (project libpatch build libraries)
  #:export (examples))

(define (make-example source)
  (c-binary
   (enabled? #t)
   (inputs
    (list (string-append "examples/" source) libpatch))
   (cflags (list "-O3" "-g" "-fcf-protection=branch"))
   (ldflags (list "-rdynamic"))
   (output
    (string-append "examples/" (basename source ".c")))))

(define examples
  (map make-example '("tutorial.c")))
