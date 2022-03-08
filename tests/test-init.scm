(use-modules
 (libpatch patch))

(test-begin "Library initialization")

(test-error "Bad ABI" &patch-exception
            (init 1))

(test-error "Finalization before initialization" &patch-exception
            (fini))

(test-assert "ABI 4" (init 4))

(test-assert "Finilization" (fini))

(test-end "Library initialization")
