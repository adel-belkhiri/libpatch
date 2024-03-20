(define libpatch-arch-sources
  (map
   (cut string-append "lib/libpatch/" conf:arch "/" <>)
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
  (list
   "lib/libpatch/core/address.c"
   "lib/libpatch/core/attr.c"
   "lib/libpatch/core/canon.c"
   "lib/libpatch/core/commit.c"
   "lib/libpatch/core/configure.c"
   "lib/libpatch/core/const.c"
   "lib/libpatch/core/coverage.c"
   "lib/libpatch/core/disable.c"
   "lib/libpatch/core/disasm.c"
   "lib/libpatch/core/drop.c"
   "lib/libpatch/core/dump.c"
   "lib/libpatch/core/dwarf.c"
   "lib/libpatch/core/dynamic.c"
   "lib/libpatch/core/enable.c"
   "lib/libpatch/core/fini.c"
   "lib/libpatch/core/gc.c"
   "lib/libpatch/core/global.c"
   "lib/libpatch/core/init.c"
   "lib/libpatch/core/integrity.c"
   "lib/libpatch/core/last-error.c"
   "lib/libpatch/core/make.c"
   "lib/libpatch/core/olx.c"
   "lib/libpatch/core/panic.c"
   "lib/libpatch/core/patch.c"
   "lib/libpatch/core/resolve.c"
   "lib/libpatch/core/states.c"
   "lib/libpatch/core/thread.c"
   "lib/libpatch/core/tls.c"
   "lib/libpatch/core/trampoline.c"
   "lib/libpatch/core/wxe.c"
   "lib/libpatch/core/page-allocator.c"))

(define libpatch-sys-sources
  (list
   "lib/libpatch/sys/io.c"
   "lib/libpatch/sys/read.c"
   "lib/libpatch/sys/sleep.c"
   "lib/libpatch/sys/write.c"))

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
              (string-append "-I" conf:srcdir "/lib/libpatch")
              (string-append "-I"
                             conf:srcdir "/lib/libpatch/"
                             conf:arch "/include")
              "-DLIBPATCH_CORE"))
   (cflags (list "-fvisibility=hidden"))
   (ldflags (list rpath))
   (libs (list "-pthread"))
   (library? #t)
   (output "lib/libpatch.so")
   (install-location conf:libdir)))
