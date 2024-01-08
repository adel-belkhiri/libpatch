(define (make-example source)
  (c-binary
   (enabled? #t)
   (inputs
    (list (string-append "examples/" source)
          libpatch))
   (cflags (list "-O3" "-g" "-fcf-protection=branch"))
   (ldflags (list "-Llib" "-rdynamic" rpath))
   (output
    (string-append "examples/" (basename source ".c")))))

(define examples
  (map make-example
       '("tutorial.c"
         "divertion.c")))
