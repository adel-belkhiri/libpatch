;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2023 Olivier Dion <odion@efficios.com>

(define-module (libpatch patch)
  #:use-module (ice-9 match)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module (rnrs bytevectors)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-9)
  #:use-module (srfi srfi-26)
  #:use-module (system foreign)
  #:use-module (system foreign-library)
  #:export (error?
            error-code
            error-origin
            error-irritants
            error-message
            location-result?
            location-result-candidate
            location-result-error
            make-address-location
            make-range-location
            make-neighbourhood-location
            make-sequence-location
            make-exec-model-probe
            make-exec-model-probe-around
            make-exec-model-probe-around-step
            make-exec-model-probe-return
            print-errors
            print-results
            init
            fini
            configure
            make
            drop
            drop-all
            enable
            enable-all
            disable
            disable-all
            states
            address
            canon
            commit
            gc
            unwind
            make-stack
            drop-stack
            switch-stack
            dump
            resolve))

;;; Records.
(define-record-type <c-struct>
  (make-c-struct/protected% ptr keep-from-gc)
  c-bytevector?
  (ptr c-struct-unwrap)
  (keep-from-gc c-struct-from-gc%))

(define* (make-c-struct/protected types vals #:optional (keep-from-gc '()))
  (make-c-struct/protected%
   (make-c-struct types vals)
   keep-from-gc))

(define-record-type <error>
  (make-error code origin irritants message)
  error?
  (code error-code)
  (origin error-origin)
  (irritants error-irritants)
  (message error-message))

(define (pointer->string/maybe-null pointer)
  (if (null-pointer? pointer)
      "(nil)"
      (pointer->string pointer)))

(define (make-errors error parsed-errors)
  (match (parse-c-struct error (list int '* '* '* '*))
    ((code origin irritants message next)
     (let ((this-error (make-error
                        code
                        (pointer->string/maybe-null origin)
                        (pointer->string/maybe-null irritants)
                        (pointer->string/maybe-null message))))
       ((if (null-pointer? next)
            reverse
            (cut make-errors next <>))
        (cons this-error parsed-errors))))))

(define-record-type <location-result>
  (make-location-result% candidate errors)
  location-result?
  (candidate location-result-candidate)
  (errors location-result-errors))

;;; Bytevector helpers.
(define (bytevector-uint-native-ref bv index size)
  (bytevector-uint-ref bv index (native-endianness) size))

(define (bytevector->uint64 bv)
  (bytevector-uint-native-ref bv 0 (sizeof uint64)))

(define (bytevector->uintptr_t bv)
  (bytevector-uint-native-ref bv 0 (sizeof uintptr_t)))

(define (bytevector->size_t bv)
  (bytevector-uint-native-ref bv 0 (sizeof size_t)))

(define (bytevector->int bv)
  (bytevector-uint-native-ref bv 0 (sizeof int)))

(define (bytevector-uint-native-set! bv index value size)
  (bytevector-uint-set! bv index value
                        (native-endianness)
                        size))

;;; Syntaxes transformers.
(define-syntax-rule (continue status
                              (success-procedure success-args ...)
                              (failure-procedure failure-args ...))
  (let ((code status))
    (cond
     ((= code ffi:PATCH_OK)
      (success-procedure success-args ...))
     ((= code ffi:PATCH_BUG)
      (throw 'PATCH_BUG))
     (else
      (failure-procedure (last-error) failure-args ...)))))

(define-syntax-rule (make-simple-wrapper around)
  (lambda (success failure . args*)
    (continue (apply around args*)
              (success)
              (failure))))

;;; Types.
(define location-results-types
  (list '* size_t))

(define option-types
  (list uintptr_t uintptr_t))

(define (make-c-location/algorithm algorithm)
  (case algorithm
    ((first FIRST) ffi:PATCH_LOCATION_FIRST)
    (else
     (throw 'todo))))

(define (make-c-location/direction direction)
  (case direction
    ((forward FORWARD) ffi:PATCH_LOCATION_FORWARD)
    ((backward BACKWARD) ffi:PATCH_LOCATION_BACKWARD)
    (else
     (throw 'todo))))

(define (make-c-abi abi)
  (case abi
    ((sysv SYSV system-v SYSTEM-V) ffi:PATCH_ABI_SYSV)
    ((os OS) ffi:PATCH_ABI_OS)
    (else (throw 'todo))))

(define (make-c-state state)
  (case state
    ((enable ENABLE enabled ENABLED) ffi:PATCH_ENABLED)
    ((disable DISABLE disabled DISABLED) ffi:PATCH_DISABLED)
    (else (throw 'todo))))

(define (make-c-trap-policy policy)
  (case policy
    ((allow ALLOW) ffi:PATCH_TRAP_POLICY_ALLOW)
    ((forbid FORBID) ffi:PATCH_TRAP_POLICY_FORBID)
    ((force FORCE) ffi:PATCH_TRAP_POLICY_FORCE)
    (else (throw 'todo))))

(define (make-c-options options)
  (let* ((len (vector-length options))
         (option-size (sizeof option-types))
         (bv (make-bytevector (* len option-size))))
    (let lp ((k 0)
             (head 0))
      (unless (= k len)
        (match (vector-ref options k)
          ((type . value)
           (let* ((value/index (+ head (alignof option-types)))
                  (type/c
                   (case type
                     ((hashmap-pow2)
                      (bytevector-uint-native-set! bv
                                                   value/index
                                                   value
                                                   (sizeof size_t))
                      ffi:PATCH_OPT_HASHMAP_POW2)
                     ((panic-hook)
                      (bytevector-uint-native-set! bv
                                                   value/index
                                                   (pointer-address
                                                    (procedure->pointer
                                                     void
                                                     value
                                                     (list '* int '*)))
                                                   (sizeof uintptr_t))
                      ffi:PATCH_OPT_PANIC_HOOK)
                     ((debuginfo-paths)
                      (bytevector-uint-native-set! bv
                                                   value/index
                                                   (pointer-address
                                                    (string->pointer value))
                                                   (sizeof '*))
                      ffi:PATCH_OPT_DEBUG_PATH)
                     ((enable-wxe?)
                      (bytevector-uint-native-set! bv
                                                   value/index
                                                   (if value 1 0)
                                                   (sizeof uint8))
                      ffi:PATCH_OPT_ENABLE_WXE)
                     (else (throw 'todo)))))
             (bytevector-uint-native-set! bv
                                          head
                                          type/c
                                          (sizeof int))))
          (_ (throw 'todo)))
        (lp (1+ k) (+ head option-size))))
    bv))

;; Utilities.
(define (make-address-location address)
  (make-c-struct/protected
   (list int int int uintptr_t)
   (list ffi:PATCH_LOCATION_ADDRESS 0 0 address)))

(define (make-range-location lower upper direction algorithm)
  (make-c-struct/protected
   (list int int int uintptr_t uintptr_t)
   (list ffi:PATCH_LOCATION_RANGE
         (make-c-location/direction direction)
         (make-c-location/algorithm algorithm)
         lower upper)))

(define (make-neighbourhood-location lower around upper direction algorithm)
  (make-c-struct/protected
   (list int int int uintptr_t uintptr_t uintptr_t)
   (list ffi:PATCH_LOCATION_NEIGHBOURHOOD
         (make-c-location/direction direction)
         (make-c-location/algorithm algorithm)
         lower around upper)))

(define (make-sequence-location addresses direction algorithm)
  (cond
   ((list? addresses)
    (make-sequence-location (list->vector addresses) direction algorithm))
   ((vector? addresses)
    (let* ((len (vector-length addresses))
           (address-size (sizeof uintptr_t))
           (bv (make-bytevector (* len address-size)))
           (bv* (bytevector->pointer bv)))
      (let lp ((k 0)
               (index 0))
        (unless (= k len)
          (bytevector-uint-native-set! bv index
                                       (vector-ref addresses k)
                                       address-size)
          (lp (+1 k) (+ index address-size))))
      (make-c-struct/protected
       (list int int int '* size_t)
       (list
        ffi:PATCH_LOCATION_SEQUENCE
        (make-c-location/direction direction)
        (make-c-location/algorithm algorithm)
        bv*
        len)
       (list bv*))))
   (else
    (throw 'todo))))

(define* (make-exec-model-probe% type procedure
                                 #:key
                                 (read ffi:PATCH_REGS_ALL)
                                 (write ffi:PATCH_REGS_ALL)
                                 (clobber ffi:PATCH_REGS_ALL)
                                 (user-data %null-pointer)
                                 (free-user-data %null-pointer))
  (let ((procedure* (procedure->pointer void procedure (list '* uint8)))
        (free-user-data* (if (null-pointer? free-user-data)
                             %null-pointer
                             (procedure->pointer void free-user-data (list '*)))))
    (make-c-struct/protected
     (list int uint64 uint64 uint64 '* '* '*)
     (list type read write clobber user-data free-user-data* procedure*)
     (list procedure procedure* free-user-data free-user-data*))))

(define (make-exec-model-probe . args)
  (apply make-exec-model-probe% ffi:PATCH_EXEC_MODEL_PROBE args))

(define (make-exec-model-probe-around . args)
  (apply make-exec-model-probe% ffi:PATCH_EXEC_MODEL_PROBE_AROUND args))

(define (make-exec-model-probe-around-step . args)
  (apply make-exec-model-probe% ffi:PATCH_EXEC_MODEL_PROBE_AROUND_STEP args))

(define (make-exec-model-probe-return . args)
  (apply make-exec-model-probe% ffi:PATCH_EXEC_MODEL_PROBE_RETURN args))

(define (print-results results)
  (let lp ((k 0))
    (unless (= k (vector-length results))
      (let ((result (vector-ref results k)))
        (let ((errors (location-result-errors result)))
          (when errors
            (print-errors
             (format #f "candidate ~a" (location-result-candidate result))
             errors)))
        (lp (1+ k))))))

(define* (print-errors context errors #:key (port (current-error-port)))
  (format port "ERRORS ~a:\n" context)
  (let lp ((k 0)
           (errors errors))
    (unless (null? errors)
      (let ((error (car errors)))
        (format port "\
\t~a:
\t\t&code: ~a
\t\t&origin: ~a
\t\t&irritants: ~a
\t\t&message: \"~a\"
" k
(error-code error)
(error-origin error)
(error-irritants error)
(error-message error)))
      (lp (1+ k)
          (cdr errors))))
  (for-each
   (lambda (error)
     (format port ""))
   errors))

;;; Wrappers.
(define (last-error)
  (let ((error* (make-c-struct (list int '* '* '* '*)
                               (list 0
                                     %null-pointer %null-pointer
                                     %null-pointer %null-pointer))))
    (ffi:patch-last-error error*)
    (make-errors error* '())))

(define* (init success failure #:optional (options '()))
  (cond
   ((list? options)
    (init success failure (list->vector options)))
   ((vector? options)
    (let ((options* (make-c-options options)))
      (continue
       (ffi:patch-init
        (bytevector->pointer options*)
        (vector-length options))
       (success)
       (failure))))
   (else
    (throw 'todo))))

(define fini (make-simple-wrapper ffi:patch-fini))

(define (configure success failure type value)
  (let ((option* (make-c-options (vector (cons type value)))))
    (continue (ffi:patch-configure (bytevector->pointer option*))
              (success)
              (failure))))

(define (make-location-result result*)
  (match (parse-c-struct result* (list uintptr_t '*))
    ((candidate errors)
     (make-location-result%
      candidate
      (if (null-pointer? errors)
          #f
          (make-errors errors '()))))))

(define (make-location-results results*)
  (match (parse-c-struct results* location-results-types)
    ((results-results results-count)
     (let ((parsed-results (make-vector results-count #f)))
       (let lp ((head (pointer-address results-results))
                (k 0))
         (if (= k results-count)
             (begin
               (ffi:patch-drop-location-results results*)
               parsed-results)
             (begin
               (vector-set! parsed-results k
                            (make-location-result
                             (make-pointer head)))
               (lp (+ head (sizeof (list uintptr_t '*)))
                   (1+ k)))))))))

(define* (make success failure location* exec-model*
               #:key (results? #t) (attr %null-pointer))
  (let ((patch* (make-c-struct (list uint64) (list 0)))
        (results* (or (and results?
                           (make-c-struct
                            location-results-types
                            (list %null-pointer 0)))
                      %null-pointer)))
    (continue
     (ffi:patch-make
      (c-struct-unwrap location*)
      (c-struct-unwrap exec-model*)
      attr
      patch*
      results*)
     (success
      (car (parse-c-struct patch* (list uint64))))
     (failure
      (and results? (make-location-results results*))))))

(define attributes-guardian
  (make-guardian))

(define (fini-attributes)
  (let ((attr (attributes-guardian)))
    (when attr
      (ffi:patch-attr-fini attr)
      (fini-attributes))))

(add-hook! after-gc-hook fini-attributes)

(define* (make-attribute #:key abi trap-policy initial-state)
  (let ((attr (make-c-struct (list int int int int)
                             (list 0 0 0 0))))
    (ffi:patch-attr-init attr)
    (when abi
      (ffi:patch-attr-set-abi attr (make-c-abi abi)))
    (when trap-policy
      (ffi:patch-attr-set-trap-policy attr (make-c-trap-policy trap-policy)))
    (when initial-state
      (ffi:patch-attr-set-initial-state attr (make-c-state initial-state)))
    (attributes-guardian attr)
    attr))

(define drop (make-simple-wrapper ffi:patch-drop))

(define drop-all (make-simple-wrapper ffi:patch-drop-all))

(define enable (make-simple-wrapper ffi:patch-enable))

(define enable-all (make-simple-wrapper ffi:patch-enable-all))

(define disable (make-simple-wrapper ffi:patch-disable))

(define disable-all (make-simple-wrapper ffi:patch-disable-all))

(define* (states success failure patch*
                 #:key (current-state? #t) (next-state? #t) (last-state? #t))
  (let* ((current-state (and current-state? (make-bytevector (sizeof int))))
         (current-state* (or (and=> current-state
                                    bytevector->pointer)
                             %null-pointer))
         (next-state (and next-state? (make-bytevector (sizeof int))))
         (next-state* (or (and=> next-state bytevector->pointer)
                          %null-pointer))
         (last-state (and last-state? (make-bytevector (sizeof int))))
         (last-state* (or (and=> last-state bytevector->pointer)
                          %null-pointer)))
    (continue (ffi:patch-states patch* current-state* next-state* last-state*)
              (success
               (and current-state? (bytevector->int current-state))
               (and next-state? (bytevector->int next-state))
               (and last-state? (bytevector->int last-state)))
              (failure))))

(define (address success failure patch*)
  (let* ((address (make-bytevector (sizeof uintptr_t)))
         (address* (bytevector->pointer address)))
    (continue (ffi:patch-address patch* address*)
              (success
               (bytevector->uintptr_t address))
              (failure))))

(define canon
  (let ((canon-types (list '* '* uint64)))
    (lambda (success failure patch*)
      (let ((canon* (make-c-struct
                     canon-types
                     (list %null-pointer %null-pointer 0))))
        (continue (ffi:patch-canon patch* canon*)
                  (apply
                   success
                   (match (parse-c-struct canon* canon-types)
                     ((module function instruction-offset)
                      (list (pointer->string module)
                            (pointer->string function)
                            instruction-offset))))
                  (failure))))))

(define commit (make-simple-wrapper ffi:patch-commit))

(define (gc success failure systems policies)
  (let ((systems* (fold
                   (lambda (system flags)
                     (case system
                       ((patch PATCH) ffi:PATCH_GC_PATCH)
                       ((dfunc DFUNC) ffi:PATCH_GC_DFUNC)
                       ((olx OLX) ffi:PATCH_GC_OLX)
                       ((all ALL) ffi:PATCH_GC_ALL)
                       (else
                        (throw 'todo))))
                   0
                   systems))
        (policies* (fold
                    (lambda (system flags)
                      (case system
                        ((patch-sync PATCH-SYNC) ffi:PATCH_GC_PATCH_SYNC)
                        (else
                         (throw 'todo))))
                    0
                    policies)))
    (continue
     (ffi:patch-gc systems* policies*)
     (success)
     (failure))))

(define unwind (make-simple-wrapper ffi:patch-unwind))

(define (make-stack success failure)
  (let* ((stack (make-bytevector (sizeof uint64)))
         (stack* (bytevector->pointer stack)))
    (continue (ffi:patch-make-stack stack*)
              (success
               (bytevector->uint64 stack))
              (failure))))

(define drop-stack (make-simple-wrapper ffi:patch-drop-stack))

(define switch-stack (make-simple-wrapper ffi:patch-switch-stack))

(define (dump success failure systems port-or-fd)
  (let ((fd* (cond
              ((port? port-or-fd)
               (port->fdes port-or-fd))
              ((number? port-or-fd)
               port-or-fd)
              (else
               (throw 'todo))))
        (systems*
         (fold
          (lambda (system flags)
            (logior
             flags
             (case system
               ((const CONST) ffi:PATCH_DUMP_CONST)
               ((disasm DISASM) ffi:PATCH_DUMP_DISASM)
               ((dwarf DWARF) ffi:PATCH_DUMP_DWARF)
               ((global GLOBAL) ffi:PATCH_DUMP_GLOBAL)
               ((olx OLX) ffi:PATCH_DUMP_OLX)
               ((wxe WXE) ffi:PATCH_DUMP_WXE)
               ((patch PATCH) ffi:PATCH_DUMP_PATCH)
               ((trampoline TRAMPOLINE) ffi:PATCH_DUMP_TRAMPOLINE)
               ((everything EVERYTHING) ffi:PATCH_DUMP_EVERYTHING)
               (else
                (throw 'todo)))))
          0
          systems)))
    (continue (ffi:patch-dump systems* fd*)
              (success)
              (failure))))

(define* (resolve success failure function #:key module (address? #t) (size? #t))
  (letrec* ((module* (or (and=> module string->pointer) %null-pointer))
            (function* (string->pointer function))
            (function-address (and address? (make-bytevector (sizeof uintptr_t))))
            (function-address*  (or (and=> function-address bytevector->pointer)
                                    %null-pointer))
            (function-size (and size? (make-bytevector (sizeof size_t))))
            (function-size* (or (and=> function-size bytevector->pointer)
                                %null-pointer)))
    (continue
     (ffi:patch-resolve module* function*
                        function-address*
                        function-size*)
     (success
      (and address? (bytevector->uintptr_t function-address))
      (and size?  (bytevector->size_t function-size)))
     (failure))))
