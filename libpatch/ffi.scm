;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

(define-module (libpatch ffi)
  #:use-module (ice-9 match)
  #:use-module (libpatch interface)
  #:use-module (libpatch module)
  #:use-module (srfi srfi-9)
  #:use-module (system foreign)
  #:export (make-probe-context
            probe-context?
            probe-user-data
            probe-program-counter
            probe-stack-pointer
            probe-status
            probe-general-registers))

(define arch
  (string->symbol (utsname:machine (uname))))

;;; Public API.
(eval-when (expand load eval)

  (define-interface <patch-public-api>
    (init                    (int "patch_init" '* size_t))
    (fini                    (int "patch_fini"))
    (configure               (int "patch_configure" '*))
    (queue                   (int "patch_queue" uint64 '*))
    (cancel                  (int "patch_cancel" uint64))
    (commit                  (int "patch_commit" '* '*))
    (drop-results            (int "patch_drop_results" '* size_t))
    (gc                      (int "patch_gc" uint64 uint64))
    (unwind                  (int "patch_unwind" size_t)))

  (load-and-link-interface <patch-public-api>
                           "libpatch"
                           (current-module)
                           #:export? #t))

;;; Enums.
(define-c-enum
  PATCH_OP_INSTALL
  PATCH_OP_UNINSTALL)

(define-c-enum
  PATCH_OK
  PATCH_EINVAL
  PATCH_ENOTSUP
  PATCH_EFINI
  PATCH_EFAIL
  PATCH_ESYS
  PATCH_ECONF
  PATCH_ENEXIST
  PATCH_EEXIST
  PATCH_EDISASM
  PATCH_EDWARF
  PATCH_EINIT
  PATCH_ETRAMP
  PATCH_EGC)

(define-c-enum
  PATCH_OPT_HASHMAP_POW2_SIZE
  PATCH_OPT_PANIC_HOOK
  PATCH_OPT_SIGILL_BOOLEAN
  PATCH_OPT_DEBUG_PATH_STR
  PATCH_OPT_WXE_BOOLEAN
  PATCH_OPT_FILTER_MODULE_STR)

;;; Constants
(define PATCH_ARG_GREGS_COUNT
  (case arch
    ((x86_64) 15)))

(define-public PATCH_FENTRY (ash 1 0))
(define-public PATCH_POST_PROBE (ash 1 1))

(define-public PATCH_GC_PFLOW (ash 1 0))
(define-public PATCH_GC_DFUNC (ash 1 0))
(define-public PATCH_GC_ALL (logior PATCH_GC_PFLOW PATCH_GC_DFUNC))

(define-public PATCH_GC_PFLOW_SYNC (ash 1 0))

;;; Typedefs.
(define <patch-type/probe> '*)

(define <patch-type/reg>
  (case arch
    ([x86_64] uint64)))

;;; Structs.
(define <patch-struct/probe-context>
  (list '* <patch-type/reg> <patch-type/reg> <patch-type/reg>
        (make-list PATCH_ARG_GREGS_COUNT <patch-type/reg>)))

(define <patch-struct/addr>
  (list uintptr_t uintptr_t))

(define-public <patch-struct/operation>
  (list unsigned-int <patch-struct/addr> <patch-type/probe> '* '* uint64 '*))

(define-public <patch-struct/result> (list '* uint64 int))

(define-public <patch-struct/opt>
  (list unsigned-int uint64))

;;; Helpers.
(define-record-type <probe-context>
  (make-probe-context% user-data pc sp status gregs)
  probe-context?
  (user-data probe-user-data)
  (pc probe-program-counter)
  (sp probe-stack-pointer)
  (status probe-status)
  (gregs probe-general-registers))

(define (make-probe-context blob)
  (apply make-probe-context%
         (parse-c-struct blob <patch-struct/probe-context>)))

(define (string-pointer x)
  (pointer-address (string->pointer x)))

(define-public (make-patch-addr addr)
  (match addr
    (((? string? sym) (? number? insn-offset))
     (list (pointer-address (string->pointer sym)) insn-offset))
    ((? number? addr)
     (list 0 addr))))

(define (->number value)
  (match value
    ((? boolean? value) (if value 1 0))
    ((? number? value) value)
    ((? pointer? ptr) (->number (pointer-address ptr)))
    ((? string? str) (->number (string->pointer str)))
    ((ret (? procedure? proc) (args ...))
     (->number (procedure->pointer ret proc args)))))

(define-public (make-opt what value)
  (list
   (case what
          ((hashmap-size) PATCH_OPT_HASHMAP_POW2_SIZE)
          ((panic-hook) PATCH_OPT_PANIC_HOOK)
          ((sigill) PATCH_OPT_SIGILL_BOOLEAN)
          ((debuginfo) PATCH_OPT_DEBUG_PATH_STR)
          ((w^x) PATCH_OPT_WXE_BOOLEAN)
          ((filter-module) PATCH_OPT_FILTER_MODULE_STR)
          (else what))
   (->number value)))
