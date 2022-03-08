(use-modules (libpatch module)
             (libpatch patch)
             (ice-9 exceptions))

(test-begin "Linkage")

(test-error "Hidden symbols are not reachable" &patch-exception
  (module-function "libpatch" "patch_init_arch"))

(test-end "Linkage")
