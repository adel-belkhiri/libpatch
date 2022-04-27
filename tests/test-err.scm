(include "common.scm")

(test-begin "Error string")

(test-assert "Contains patch_cancel(N)"
  (let ((N (random 100)))
    (guard (exn ((patch-exception? exn)
                 (string-contains (exception-message exn)
                                  (format #f "patch_cancel(~a)" N)))
                (else #f))
      (cancel N))))

(test-end "Error string")

(fini)
