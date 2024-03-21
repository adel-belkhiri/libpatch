(define-module (tests test-manpages)
  #:use-module ((config) #:prefix conf:)
  #:use-module (srfi srfi-64)
  #:use-module (tools invoke))

(define manpages
  '("patch-coverage.1"
    "libpatch-x86-64.3"
    "libpatch.3"
    "patch_address.3"
    "patch_attr_fini.3"
    "patch_attr_init.3"
    "patch_attr_set_abi.3"
    "patch_attr_set_initial_state.3"
    "patch_attr_set_trap_policy.3"
    "patch_canon.3"
    "patch_commit.3"
    "patch_configure.3"
    "patch_disable.3"
    "patch_disable_all.3"
    "patch_drop.3"
    "patch_drop_all.3"
    "patch_drop_stack.3"
    "patch_dump.3"
    "patch_enable.3"
    "patch_enable_all.3"
    "patch_fini.3"
    "patch_gc.3"
    "patch_init.3"
    "patch_last_error.3"
    "patch_make.3"
    "patch_make_stack.3"
    "patch_migrate_stack.3"
    "patch_resolve.3"
    "patch_states.3"
    "patch_switch_stack.3"
    "patch_this_task.3"
    "patch_unwind.3"))

(define (test-manpage manpage)
  (test-assert manpage
    (invoke "man" (list manpage)
            (const #t)
            raise-invoke-exception)))

(test-begin "manpages" (length manpages))

(unless (and conf:build-manpages conf:has-man)
  (test-skip (length manpages)))

(for-each test-manpage manpages)

(test-end "manpages")
