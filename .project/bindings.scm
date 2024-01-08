(define guile-sources
  '("guile/libpatch/ffi.scm"
    "guile/libpatch/patch.scm"))

(define guile-modules
  (map
   (lambda (source)
     (guile-module
      (inputs (list source libpatch))
      (load-paths (list
                   (string-append
                    (builddir) "/guile")
                   (string-append
                    (srcdir) "/guile")))
      (install-location guile-go-dir)))
   guile-sources))
