(define-module (libpatch ffi)
  #:use-module (ice-9 match)
  #:use-module (libpatch interface)
  #:use-module (libpatch module)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-9)
  #:use-module (system foreign)
  #:export (make-probe-context
            probe-context?
            probe-user-data
            probe-program-counter
            probe-stack-pointer
            probe-status
            probe-general-registers))

(eval-when (expand load eval)

  (define-interface <patch-public-api>
    (init                    (int "patch_init" '* size_t))
    (fini                    (int "patch_fini"))
    (configure               (int "patch_configure" '*))
    (trampoline-size/generic (int "patch_generic_trampoline_size" '*))
    (add-trampoline/generic  (int "patch_add_generic_trampoline" uintptr_t))
    (queue                   (int "patch_queue" uint64 '*))
    (cancel                  (int "patch_cancel" uint64))
    (commit                  (int "patch_commit" '* '*))
    (drop-results            (int "patch_drop_results" '*)))

  (load-and-link-interface <patch-public-api>
                           "libpatch"
                           (current-module)
                           #:export? #t))

(define arch
  (string->symbol (utsname:machine (uname))))

(define <patch-type/reg>
  (case arch
    ([x86_64] uint64)))

(define PATCH_ARG_GREGS_COUNT
  (case arch
    ([x86_64] 15)))

(define <patch-struct/probe-context>
  (list '* <patch-type/reg> <patch-type/reg> <patch-type/reg>
        (make-list PATCH_ARG_GREGS_COUNT <patch-type/reg>)))

(define <patch-type/probe> '*)

(define <patch-struct/addr>
  (list unsigned-int uintptr_t uintptr_t))


(define-public <patch-struct/operation>
  (list unsigned-int <patch-struct/addr> <patch-type/probe> '* uint64))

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

(define-syntax-rule (define-c-enum values ...)
  (let ((enum (list (quote values) ...)))
    (fold (lambda (sym value)
            (module-define! (current-module) sym value)
            (1+ value))
          0 enum)
    (module-export! (current-module) enum)))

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
  PATCH_ECONF)

(define-c-enum
  PATCH_OPT_HASHMAP_POW2_SIZE)

(eval-when (expand load eval)
  (define-c-enum
    PATCH_ADDR_FSYMA
    PATCH_ADDR_FSYMI
    PATCH_ADDR_FSYMB
    PATCH_ADDR_FADDRA
    PATCH_ADDR_FADDRI
    PATCH_ADDR_FADDRB))

(define-public <patch-result> (list uint64 int))

(define (pointer?->address maybe-ptr)
  (if (pointer? maybe-ptr)
      (pointer-address maybe-ptr)
      maybe-ptr))

(define-public (make-patch-addr addr)
  (match addr
    (((? pointer? func) offset)
     (list PATCH_ADDR_FSYMI
           (pointer-address func) offset))
    (((? string? func) offset)
     (list PATCH_ADDR_FSYMI
           (pointer-address (string->pointer func)) offset))
    ((? number? abs) (list PATCH_ADDR_FADDRA 0 abs))
    (((? number? abs)) (list PATCH_ADDR_FADDRA 0 abs))))
