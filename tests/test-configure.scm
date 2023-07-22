(define-module (tests test-configure)
  #:use-module (ice-9 match)
  #:use-module (srfi srfi-64)
  #:use-module (system foreign)
  #:use-module (tests common)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module ((libpatch patch) #:prefix patch:))

(define (panic-hook file linum func-name)
  (throw 'PANIC (pointer->string file) linum (pointer->string func-name)))

(test-begin "patch_configure" 7)

(test-before-init patch:configure 'hashmap-pow2 1)

(test-eq "PATCH_OPT_HASHMAP_POW2_SIZE"
  'success
  (patch:configure
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_ERR_NOT_SUP)
          'success
          (patch:print-errors (list error)))))
   'hashmap-pow2
   1))

(test-assert "PATCH_OPT_ENABLE_WXE_BOOLEAN"
  (patch:configure
   (const #f)
   (match-lambda
     ((error)
      (if (= (patch:error-code error) ffi:PATCH_ERR_NOT_SUP)
          'success
          (patch:print-errors (list error)))))
   'enable-wxe?
   #t))

(test-assert "Null option"
  (= ffi:PATCH_ERR_INVAL
     (ffi:patch-configure %null-pointer)))

(test-assert "Bad option type"
  (= ffi:PATCH_ERR_NOT_SUP
     (ffi:patch-configure
      (make-c-struct (list int '*)
                     (list -1 %null-pointer)))))

(test-eq "PATCH_OPT_PANIC_HOOK"
  'success
  (patch:configure
   (const 'success)
   (lambda (errors)
     (patch:print-errors "configure " errors))
   'panic-hook
   panic-hook))

(test-eq "PATCH_OPT_DEBUG_PATH_STRING"
  'success
  (patch:configure
   (const 'success)
   (lambda (errors)
     (patch:print-errors "configure" errors))
   'debuginfo-paths
   "some-debuginfo-path"))

(test-end "patch_configure")
