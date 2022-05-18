;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

;;; Commentary:
;;;
;;; A foreign interface (fi) is a set of primitive functions that can be found
;;; in a shared library.  A primitive function is a C function that has an
;;; unique identifier.  All primitive functions are bind to a name that can
;;; differ from its C identifier.
;;;
;;; By defining a fi, a module can generate stubs for it using
;;; MAKE-INTERFACE-STUBS.  These stubs can be generated at expand and load
;;; time using EVAL-WHEN.  Stubs are simple procedure that generate an error
;;; stating that the implementation is missing for this function.
;;;
;;; It's then possible at runtime to choose for the implementation using
;;; either INSTALL-INTERFACE-FROM-MODULE or LOAD-AND-LINK-INTERFACE, depending
;;; on where one can find the implementation.  This process can be repeat
;;; multiple time to select new implementation at runtime, allowing for live
;;; reload of C functions.
;;;
;;; Code:

(define-module (libpatch interface)
  #:use-module (ice-9 exceptions)
  #:use-module (libpatch module)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-9)
  #:use-module (system foreign)
  #:re-export (int8
               uint8
               uint16
               int16
               uint32
               int32
               uint64
               int64
               float
               double
               int
               unsigned-int
               long
               unsigned-long
               short
               unsigned-short
               size_t
               ssize_t
               ptrdiff_t
               intptr_t
               uintptr_t
               void)
  #:export (define-c-enum
            define-interface
            install-interface-from-module
            load-and-link-interface
            make-interface-stubs))

(define-syntax-rule (define-c-enum values ...)
  (eval-when (expand load eval)
    (let ((enum (list (quote values) ...)))
      (fold (lambda (sym value)
              (module-define! (current-module) sym value)
              (1+ value))
            0 enum)
      (module-export! (current-module) enum))))

(define-record-type <interface>
  (make-interface bindings return-types names arguments)
  interface?
  (bindings interface-bindings)
  (return-types interface-ffi-return-types)
  (names interface-ffi-names)
  (arguments interface-ffi-arguments))

(define-syntax define-interface
  (lambda (x)
    "Define a foreign interface.

@example
(define-interface @var{my-interface}
  (string-compare (int \"strcmp\" '* '*))
  (copy-memory ('* \"memcpy\" '* '* size_t)))
@end example

The then defined foreign interface can then be used by
@code{make-interface-stubs}, @code{install-interface-from-module} and
@code{load-and-link-interface}.
"
    (syntax-case x ()
      [(_ interface-id (binding (return-type name args ...)) ...)
       (identifier? #'interface-id)
       #'(define interface-id
           (make-interface
            (list (quote binding) ...)
            (list return-type ...)
            (list name ...)
            (list (list args ...) ...)))])))

(define-syntax make-interface-stubs
  (lambda (x)
    (syntax-case x ()
      [(_ interface args ...)
       (identifier? #'interface)
       #`(make-interface-stubs% interface
                                args ...
                                #:name #,(datum->syntax
                                          x (symbol->string (syntax->datum #'interface))))])))

(define* (make-interface-stubs% interface
                                #:optional (module (current-module))
                                #:key
                                (export? #t)
                                (name ""))
  "Generate stub functions in @var{module} for foreign @var{interface}.

If @var{#:export?} is #t (default), then all bindings in @var{interface} are
exported.

Throw @code{'bad-interface} if @var{interface} is not an interface defined by
@code{define-interface}."

  (unless (interface? interface)
    (throw 'bad-interface interface))

  (let ([bindings (interface-bindings interface)])

    (for-each
     (lambda (binding)
       (module-define! module
                       binding
                       (lambda _
                         (raise-exception
                          (make-exception
                           (make-non-continuable-error)
                           (make-exception-with-origin (module-name module))
                           (make-exception-with-irritants binding)
                           (make-exception-with-message
                            (string-append "Missing implementation of interface " name)))))))
     bindings)

    (when export?
      (module-export! module bindings))))

(define* (install-interface-from-module interface provider
                                        #:optional (module (current-module)))
  "Install foreign @var{interface} in @var{module} from @var{provider}.

Throw @code{'bad-interface} if @var{interface} is not an interface defined by
@code{define-interface}."
  (unless (interface? interface)
    (throw 'bad-interface interface))
  (module-use! module provider)
  (module-re-export! module (interface-bindings interface)))

(define* (load-and-link-interface interface library-name
                                  #:optional (module (current-module))
                                  #:key
                                  (export? #t)
                                  (renamer identity)
                                  resolver
                                  catch-dlsym)
  "Install foreign @var{interface} in @var{module} from @var{library-name}.

If @var{#:export?} is #t (default), then all bindings in @var{interface} are
exported.

It's possible to rename the foreign function names of @var{interface} with
@var{#:renamer}.

It's possible to pass a procedure to @var{#:resolver} to change the arguments
of the base resolver.  The procedure should have the form:
@example
(lambda (next binding return-type name arguments)
  ;; Change things here before calling next.
  (next binding return-type name arguments))
@end example

It's possible to handle exceptions during linking with @var{#:catch-dlsym}
which is a procedure of the form @code{(lambda (binding key args) ...)}.  If
ppnot, the exception is re-throw to the caller.  This can be used to define a
fallback implementation if a binding is missing in @var{library-name}.

Throw @code{'bad-interface} if @var{interface} is not an interface defined by
@code{define-interface}."

  (unless (interface? interface)
    (throw 'bad-interface interface))

  (letrec ([bindings (interface-bindings interface)]
           [library (load-module library-name)]
           [next (lambda (binding return-type name arguments)
                   (module-function library
                                    (renamer name)
                                    #:return-type return-type
                                    #:arg-types arguments
                                    #:return-errno? #f))])
    (for-each
     (lambda (binding return-type name arguments)
       (with-exception-handler
           (lambda (e)
             (if catch-dlsym
                 (catch-dlsym binding e)
                 (raise-exception
                  (make-exception
                   (make-non-continuable-error) e))))
         (lambda ()
           (module-define! module binding
                           (if resolver
                               (resolver next binding return-type name arguments)
                               (next binding return-type name arguments)))
           (let ((ref (module-ref module binding)))
             (when (procedure? ref)
               (set-procedure-property! ref 'name binding)))
           (when export?
             (module-export! module (list binding))))))

     bindings
     (interface-ffi-return-types interface)
     (interface-ffi-names interface)
     (interface-ffi-arguments interface))

    (when export?
      module-export! module bindings)))
