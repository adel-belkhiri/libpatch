(use-modules (libpatch module))

(test-begin "Linkage")

(test-error "Hidden symbols are not reachable"
  (module-function "libpatch" "patch_init_arch"))

(test-end "Linkage")
