(use-modules
 (ice-9 exceptions)
 (libpatch patch)
 ((libpatch ffi) #:prefix ffi:))

(test-begin "Library initialization")

(test-eq "Finalization before initialization"
  ffi:PATCH_EINIT (ffi:fini))

(test-assert "Empty init" (init '()))

(test-assert "Finilization" (fini))

(test-end "Library initialization")
