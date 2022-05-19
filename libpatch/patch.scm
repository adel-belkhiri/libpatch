;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

(define-module (libpatch patch)
  #:use-module (ice-9 exceptions)
  #:use-module (ice-9 match)
  #:use-module (ice-9 receive)
  #:use-module (rnrs bytevectors)
  #:use-module (srfi srfi-1)
  #:use-module (system foreign)
  #:use-module ((libpatch ffi) #:prefix ffi:)
  #:use-module (libpatch module)
  #:export (configure
            last-error-string
            init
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

(define-public (&bad-trampoline! trampoline)
  (raise-exception
   (make-exception
    (make-exception-with-irritants trampoline)
    (make-patch-exception (last-error-string)))))

(define-public (&bad-cookie! cookie)
  (raise-exception
   (make-exception
    (make-exception-with-irritants cookie)
    (make-patch-exception (last-error-string)))))

(define-public (&bad-op! . args)
  (raise-exception
   (make-exception
    (make-exception-with-irritants args)
    (make-patch-exception (last-error-string)))))

(define-public (&bad-commit! results)
  (raise-exception
   (make-exception
    (make-exception-with-irritants results)
    (make-patch-exception (last-error-string)))))

(define (wrap-ff ff)
  (lambda args
    (let ((err (apply ff args)))
      (if (= ffi:PATCH_OK err)
          #t
          (raise-exception
           (make-exception
            (make-exception-with-irritants err)
            (make-patch-exception (last-error-string))))))))

(define init% (wrap-ff ffi:init))
(define fini  (wrap-ff ffi:fini))
(define configure% (wrap-ff ffi:configure))
(define add-trampoline/generic% (wrap-ff ffi:add-trampoline/generic))
(define queue% (wrap-ff ffi:queue))
(define cancel% (wrap-ff ffi:cancel))

(define write-c-struct (@@ (system foreign) write-c-struct))

(define (make-c-struct/list types vals)
  (let ((bv (make-bytevector (* (length vals) (sizeof types)) 0)))
    (let lp ((offset 0)
             (vals vals))
      (if (null? vals)
          (bytevector->pointer bv)
          (begin
            (write-c-struct bv offset types (car vals))
            (lp (+ offset (sizeof types)) (cdr vals)))))))

(define (alist->options alist)
  (map (lambda (what&value)
         (let ((value (cdr what&value)))
           (ffi:make-opt (car what&value)
                         (cdr what&value))))
       alist))

(define (init alist)
  (init% (make-c-struct/list ffi:<patch-struct/opt>
                             (alist->options alist))
         (length alist)))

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

(define* (queue type probe addr
                #:key
                (post-probe %null-pointer)
                (user-data %null-pointer))
  (let* ((type (case type
                 ((install) ffi:PATCH_OP_INSTALL)
                 ((uninstall) ffi:PATCH_OP_UNINSTALL)
                 (else type)))
         (op (make-c-struct ffi:<patch-struct/operation>
                            (list type
                                  (ffi:make-patch-addr addr)
                                  probe
                                  post-probe
                                  user-data
                                  0))))
    (if (apply queue% (list 0 op))
        (last (parse-c-struct op ffi:<patch-struct/operation>))
        (raise-exception (&bad-op! type probe addr)))))

(define (cancel cookie)
  (cancel% cookie))

(define (parse-result result)
  (match (parse-c-struct result ffi:<patch-struct/result>)
    ((cookie err err-str)
     (list cookie err (pointer->string err-str)))))

(define (commit)
  (let ([presults (make-c-struct (list '*) (list %null-pointer))]
        [pcount (make-c-struct (list size_t) (list 0))])
    (dynamic-wind
      (const #f)
      (lambda ()
        (if (= ffi:PATCH_OK (ffi:commit presults pcount))
            #t
            (&bad-commit!
             (let ([count (car (parse-c-struct pcount (list size_t)))])
               (let lp ([vec (make-vector count #f)]
                        [ptr (dereference-pointer presults)]
                        [k 0])
                 (if (< k count)
                     (begin
                       (vector-set! vec k (parse-result ptr))
                       (lp vec
                           (make-pointer (+ (sizeof ffi:<patch-struct/result>)
                                            (pointer-address ptr)))
                           (1+ k)))
                     vec))))))
      (lambda ()
        (ffi:drop-results (dereference-pointer presults))))))

(define (configure what value)
  (configure%
   (make-c-struct ffi:<patch-struct/opt>
                  (ffi:make-opt what value))))

(define (last-error-string)
  (pointer->string (ffi:error-string)))
