;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2023 Olivier Dion <odion@efficios.com>

(define-module (libpatch ffi)
  #:use-module (system foreign)
  #:use-module (system foreign-library))

(define libpatch
  (load-foreign-library "libpatch"))

(define-syntax-rule (define-foreign name binding types ...)
  (define-public name
    (foreign-library-function libpatch binding
                              #:return-type int
                              #:arg-types (list types ...)
                              #:return-errno? #f)))

(define-public PATCH_BUG -1)
(define-public PATCH_OK 0)
(define-public PATCH_ERR_ABI 1)
(define-public PATCH_ERR_BAD_REF 2)
(define-public PATCH_ERR_DISASM 3)
(define-public PATCH_ERR_EXEC_MODEL_VIOLATION 4)
(define-public PATCH_ERR_FAIL 5)
(define-public PATCH_ERR_GC 6)
(define-public PATCH_ERR_INVAL 7)
(define-public PATCH_ERR_LOCATION 8)
(define-public PATCH_ERR_NOT_SUP 9)
(define-public PATCH_ERR_SYS 10)
(define-public PATCH_NOP 11)
(define-public PATCH_ERR_INIT 12)

(define-public PATCH_GC_PATCH (ash 1 0))
(define-public PATCH_GC_DFUNC (ash 1 1))
(define-public PATCH_GC_OLX (ash 1 2))
(define-public PATCH_GC_ALL #xFFFFFFFFFFFFFFFF)

(define-public PATCH_GC_PATCH_SYNC (ash 1 0))

(define-public PATCH_REGS_ALL #xFFFFFFFFFFFFFFFF)

(define-public PATCH_SYSTEM_STACK %null-pointer)

(define-public PATCH_DUMP_CONST (ash 1 0))
(define-public PATCH_DUMP_DISASM (ash 1 1))
(define-public PATCH_DUMP_DWARF (ash 1 2))
(define-public PATCH_DUMP_GLOBAL (ash 1 3))
(define-public PATCH_DUMP_OLX (ash 1 4))
(define-public PATCH_DUMP_WXE (ash 1 5))
(define-public PATCH_DUMP_PATCH (ash 1 6))
(define-public PATCH_DUMP_TRAMPOLINE (ash 1 7))
(define-public PATCH_DUMP_EVERYTHING #xFFFFFFFFFFFFFFFF)

(define-public PATCH_LOCATION_ADDRESS 0)
(define-public PATCH_LOCATION_RANGE 1)
(define-public PATCH_LOCATION_NEIGHBOURHOOD 2)
(define-public PATCH_LOCATION_SEQUENCE 3)

(define-public PATCH_LOCATION_FORWARD 0)
(define-public PATCH_LOCATION_BACKWARD 1)

(define-public PATCH_LOCATION_FIRST 0)

(define-public PATCH_EXEC_MODEL_PROBE 0)
(define-public PATCH_EXEC_MODEL_PROBE_AROUND 1)
(define-public PATCH_EXEC_MODEL_PROBE_AROUND_STEP 2)
(define-public PATCH_EXEC_MODEL_PROBE_RETURN 3)

(define-public PATCH_ABI_SYSV 0)
(define-public PATCH_ABI_OS PATCH_ABI_SYSV)

(define-public PATCH_DISABLED 0)
(define-public PATCH_ENABLED 1)

(define-public PATCH_OPT_HASHMAP_POW2 0)
(define-public PATCH_OPT_PANIC_HOOK 1)
(define-public PATCH_OPT_DEBUG_PATH 2)
(define-public PATCH_OPT_ENABLE_WXE 3)

(define-public PATCH_TRAP_POLICY_ALLOW 0)
(define-public PATCH_TRAP_POLICY_FORBID 1)
(define-public PATCH_TRAP_POLICY_FORCE 2)

(define-foreign patch-last-error "patch_last_error" '*)

(define-foreign patch-init "patch_init" '* size_t)

(define-foreign patch-fini "patch_fini")

(define-foreign patch-configure "patch_configure" '*)

(define-foreign patch-attr-init "patch_attr_init" '*)

(define-foreign patch-attr-fini "patch_attr_fini" '*)

(define-foreign patch-attr-set-abi "patch_attr_set_abi" '* int)

(define-foreign patch-attr-set-trap-policy "patch_attr_set_trap_policy" '* int)

(define-foreign patch-attr-set-initial-state "patch_attr_set_initial_state" '* int)

(define-foreign patch-make "patch_make" '* '* '* '* '*)

(define-foreign patch-drop "patch_drop" uint64)

(define-foreign patch-drop-all "patch_drop_all")

(define-foreign patch-drop-location-results "patch_drop_location_results" '*)

(define-foreign patch-enable "patch_enable" uint64)

(define-foreign patch-enable-all "patch_enable_all")

(define-foreign patch-disable "patch_disable" uint64)

(define-foreign patch-disable-all "patch_disable_all")

(define-foreign patch-states "patch_states" uint64 '* '* '*)

(define-foreign patch-address "patch_address" uint64 '*)

(define-foreign patch-canon "patch_canon" uint64 '*)

(define-foreign patch-commit "patch_commit")

(define-foreign patch-gc "patch_gc" uint64 uint64)

(define-foreign patch-unwind "patch_unwind" size_t)

(define-foreign patch-make-stack "patch_make_stack" '*)

(define-foreign patch-drop-stack "patch_drop_stack" uint64)

(define-foreign patch-switch-stack "patch_switch_stack" uint64)

(define-foreign patch-dump "patch_dump" uint64 int)

(define-foreign patch-resolve "patch_resolve" '* '* '* '*)
