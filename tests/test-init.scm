(use-modules
 (ice-9 exceptions)
 (libpatch patch))

(test-begin "Library initialization")

(test-assert "Finalization before initialization"
  (guard (exn ((patch-exception? exn) #t)
              (else #f))
    (fini)
    #f))

(test-assert (init '()))

(test-assert "Finilization" (fini))

(test-end "Library initialization")
