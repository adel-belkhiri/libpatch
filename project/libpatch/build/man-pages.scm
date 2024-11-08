(define-module (project libpatch build man-pages)
  #:use-module ((config) #:prefix conf:)
  #:use-module (ice-9 string-fun)
  #:use-module (project build)
  #:use-module (project build manpage emacs-org)
  #:use-module (srfi srfi-26)
  #:export (man-pages))

(define (make-manpage source section)
  (manpage
   (enabled? conf:build-manpages)
   (highlight? conf:manpages-source-highlight)
   (inputs
    (list source))
   (output
    (string-replace-substring source ".org" ""))
   (install-location
    (format #f "~a/man~d" conf:mandir section))))

(define man-pages
  (append
   (map
    (cut make-manpage <> 1)
    '("doc/man/man1/patch-coverage.1.org"))
   (map
    (cut make-manpage <> 3)
    '("doc/man/man3/libpatch-x86-64.3.org"
      "doc/man/man3/libpatch.3.org"
      "doc/man/man3/patch_address.3.org"
      "doc/man/man3/patch_attr_fini.3.org"
      "doc/man/man3/patch_attr_init.3.org"
      "doc/man/man3/patch_attr_set_abi.3.org"
      "doc/man/man3/patch_attr_set_initial_state.3.org"
      "doc/man/man3/patch_attr_set_trap_policy.3.org"
      "doc/man/man3/patch_canon.3.org"
      "doc/man/man3/patch_commit.3.org"
      "doc/man/man3/patch_configure.3.org"
      "doc/man/man3/patch_disable.3.org"
      "doc/man/man3/patch_disable_all.3.org"
      "doc/man/man3/patch_drop.3.org"
      "doc/man/man3/patch_drop_all.3.org"
      "doc/man/man3/patch_drop_stack.3.org"
      "doc/man/man3/patch_dump.3.org"
      "doc/man/man3/patch_enable.3.org"
      "doc/man/man3/patch_enable_all.3.org"
      "doc/man/man3/patch_fini.3.org"
      "doc/man/man3/patch_gc.3.org"
      "doc/man/man3/patch_init.3.org"
      "doc/man/man3/patch_last_error.3.org"
      "doc/man/man3/patch_make.3.org"
      "doc/man/man3/patch_make_stack.3.org"
      "doc/man/man3/patch_migrate_stack.3.org"
      "doc/man/man3/patch_resolve.3.org"
      "doc/man/man3/patch_states.3.org"
      "doc/man/man3/patch_switch_stack.3.org"
      "doc/man/man3/patch_this_task.3.org"
      "doc/man/man3/patch_unwind.3.org"))))
