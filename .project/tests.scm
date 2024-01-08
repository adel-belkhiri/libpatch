(define libtest
  (c-binary
   (inputs
    (list (string-append "tests/libtest/" conf:arch "/program.S")))
   (library? #t)
   (output "tests/libtest.so")))

(define native-tests
  (let ((maybe-sanitize-thread
         (if conf:tsan-native-benchmarks
             '("-fsanitize=thread")
             '())))
    (map
     (match-lambda
       ((source extra-cflags)
        (c-binary
         (enabled? #t)
         (inputs
          (list (string-append "tests/natives/" source)
                libpatch))
         (cflags
          (append
           (list "-O3 -ggdb3")
           extra-cflags))
         (ldflags (list "-Llib" "-rdynamic" rpath))
         (libs (list "-pthread"))
         (output
          (string-append "tests/natives/" (basename source ".c"))))))
     `(("stress.c" ,maybe-sanitize-thread)
       ("stress-gc.c" ,maybe-sanitize-thread)
       ("tail-call.c" ())
       ("float.c" ())))))
