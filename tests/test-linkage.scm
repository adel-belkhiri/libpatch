(define-module (tests test-linkage)
  #:use-module (libpatch patch)
  #:use-module (system foreign-library)
  #:use-module (srfi srfi-64))

(test-begin "linkage" 1)

(test-eq "Hidden symbols are not reachable"
  'success
  (catch 'misc-error
    (lambda ()
      (foreign-library-pointer "libpatch" "patch_init_arch"))
    (const 'success)))

(test-end "linkage")
