(define-module (libpatch patch)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 match)
  #:use-module (ice-9 receive)
  #:use-module (system foreign)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module (libpatch module)
  #:export (init
            fini
            trampoline-size/generic
            add-trampoline/generic
            queue
            cancel
            commit
            patch-exception?
            &patch-exception))

(define-exception-type &patch-exception &message
  make-patch-exception
  patch-exception?)

(define-public (&bad-abi! abi-version)
  (raise-exception
   (make-exception
    (make-exception-with-irritants abi-version)
    (make-patch-exception "Bad ABI version"))))

(define-public (&bad-trampoline! trampoline)
  (raise-exception
   (make-exception
    (make-exception-with-irritants trampoline)
    (make-patch-exception "Bad trampoline"))))

(define-public (&bad-cookie! cookie)
  (raise-exception
   (make-exception
    (make-exception-with-irritants cookie)
    (make-patch-exception "Bad cookie"))))

(define-public (&bad-commit! results)
  (raise-exception
   (make-exception
    (make-exception-with-irritants results)
    (make-patch-exception "Error while commiting patch"))))

(define (wrap-ff ff)
  (lambda args
    (let ((err (apply ff args)))
      (if (= ffi:PATCH_OK err)
          #t
          (raise-exception
           (make-exception
            (make-exception-with-irritants err)
            (make-patch-exception
             (string-append
              "Error while calling "
              (or (procedure-name ff) "")))))))))

(define init% (wrap-ff ffi:init))
(define fini  (wrap-ff ffi:fini))
(define add-trampoline/generic% (wrap-ff ffi:add-trampoline/generic))
(define queue% (wrap-ff ffi:queue))
(define cancel% (wrap-ff ffi:cancel))

(define (init abi-version . options)
  (init% abi-version %null-pointer))

(define trampoline-size/generic
  (let ((size #f))
    (lambda ()
      (unless size
        (set! size
              (let ((size (make-c-struct (list size_t) (list 0))))
                (if (= ffi:PATCH_OK (ffi:trampoline-size/generic size))
                    (car (parse-c-struct size (list size_t)))
                    0))))
      size)))

(define (add-trampoline/generic at)
  (add-trampoline/generic%
   (cond
    ([number? at] at)
    ([pointer? at] (pointer-address at))
    (else (&bad-trampoline! at)))))

(define (queue op . probe-args)
  (let ((cookie (make-c-struct (list uint64) (list 0)))
        (op (case op
              ((install) ffi:PATCH_OP_INSTALL)
              ((uninstall) ffi:PATCH_OP_UNINSTALL)
              (else op))))
    (apply queue%
           (match probe-args
             ([addr probe user-data]
              (list addr %null-pointer 0 op probe user-data cookie))
             ([func func-offset probe user-data]
              (list 0 func func-offset op probe user-data cookie))))
    (car (parse-c-struct cookie (list uint64)))))

(define (cancel cookie)
  (cancel% cookie))

(define free
  (module-function #f "free"
                   #:arg-types (list '*)))

(define (commit)
  (let ([presults (make-c-struct (list '*) (list %null-pointer))]
        [pcount (make-c-struct (list size_t) (list 0))])
    (if (= ffi:PATCH_OK (ffi:commit presults pcount))
        #t
        (&bad-commit!
         (let ([count (car (parse-c-struct pcount (list size_t)))])
           (let lp ([vec (make-vector count #f)]
                    [ptr (dereference-pointer presults)]
                    [k 0])
             (if (< k count)
                 (begin
                   (vector-set! vec k (parse-c-struct ptr ffi:<patch-result>))
                   (lp vec
                       (make-pointer (+ (sizeof ffi:<patch-result>)
                                        (pointer-address ptr)))
                       (1+ k)))
                 (begin
                   (free (dereference-pointer presults))
                   vec))))))))
