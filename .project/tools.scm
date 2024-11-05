(define libpatch-ftrace
  (c-binary
   (enabled? conf:build-libpatch-ftrace)
   (inputs
    (list "src/lib/libpatch-ftrace/libpatch-ftrace.c" libpatch))
   (external-dependencies
    (list conf:lttng-ust))
   (cppflags
    (list (string-append "-I" conf:srcdir "/src/lib/libpatch-ftrace")))
   (cflags (list "-fvisibility=hidden"))
   (ldflags (list rpath))
   (library? #t)
   (output "src/lib/libpatch-ftrace.so")
   (install-location conf:libdir)))

(define libpatch-coverage
  (c-binary
   (enabled? conf:build-libpatch-coverage)
   (inputs
    (list
     "src/lib/libpatch-coverage/libpatch-coverage.c"
     libpatch))
   (external-dependencies
    (list conf:capstone))
   (cflags (list "-fvisibility=hidden"))
   (ldflags (list rpath))
   (library? #t)
   (output "src/lib/libpatch-coverage.so")
   (install-location conf:libdir)))

(define libpatch-integrity
  (c-binary
   (enabled? conf:build-libpatch-integrity)
   (inputs
    (list
     "src/lib/libpatch-integrity/libpatch-integrity.c"
     libpatch))
   (external-dependencies
    (list conf:capstone))
   (cflags (list "-fvisibility=hidden"))
   (ldflags (list rpath))
   (library? #t)
   (output "src/lib/libpatch-integrity.so")
   (install-location conf:libdir)))
