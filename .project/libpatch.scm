(define libpatch-arch-sources
  (map
   (cut string-append "src/lib/libpatch/" conf:arch "/" <>)
   (match conf:arch
     ("x86_64"
      (list
       "const.c"
       "disasm.c"
       "dwarf.c"
       "dynamic.c"
       "generic-handlers.S"
       "init.c"
       "patch.c"
       "ret-handlers.S")))))

(define libpatch-core-sources
  (map
   (cut string-append "src/lib/libpatch/core/" <>)
   '("address.c"
     "attr.c"
     "canon.c"
     "commit.c"
     "configure.c"
     "const.c"
     "coverage.c"
     "disable.c"
     "disasm.c"
     "drop.c"
     "dump.c"
     "dwarf.c"
     "dynamic.c"
     "enable.c"
     "fini.c"
     "gc.c"
     "global.c"
     "init.c"
     "integrity.c"
     "last-error.c"
     "make.c"
     "olx.c"
     "panic.c"
     "patch.c"
     "resolve.c"
     "states.c"
     "thread.c"
     "tls.c"
     "trampoline.c"
     "wxe.c"
     "page-allocator.c")))

(define libpatch-sys-sources
  (map
   (cut string-append "src/lib/libpatch/sys/" <>)
   '("io.c"
    "read.c"
    "sleep.c"
    "write.c")))

(define libpatch
  (c-binary
   (inputs
    (append
     libpatch-arch-sources
     libpatch-core-sources
     libpatch-sys-sources))
   (external-dependencies
    (list conf:capstone
          conf:libdw
          conf:libolx
          conf:liburcu-bp))
   (cppflags (list
              (string-append "-I" conf:srcdir "/src/lib/libpatch")
              (string-append "-I"
                             conf:srcdir "/src/lib/libpatch/"
                             conf:arch "/include")
              "-DLIBPATCH_CORE"))
   (cflags (list "-fvisibility=hidden"))
   (ldflags (list rpath))
   (libs (list "-pthread"))
   (library? #t)
   (output "src/lib/libpatch.so")
   (install-location conf:libdir)))
