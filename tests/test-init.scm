(use-modules
 (ice-9 exceptions)
 (libpatch patch))

(test-begin "Library initialization")

(test-assert "Too low ABI"
  (guard (exn ((patch-exception? exn) #t)
              (else #f))
    (init 1)
    #f))


(test-assert "Too huge ABI"
  (guard (exn ((patch-exception? exn) #t)
              (else #f))
    (init 100000)
    #f))

(test-assert "Finalization before initialization"
  (guard (exn ((patch-exception? exn) #t)
              (else #f))
    (fini)
    #f))

(test-assert "ABI 4" (init 4))

(test-assert "Finilization" (fini))

(test-end "Library initialization")
