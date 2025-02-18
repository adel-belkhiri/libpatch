(define-module (project oop)
  #:use-module (ice-9 exceptions)
  #:use-module (oop goops)
  #:use-module (srfi srfi-1)
  #:export (<project-class>
            object-source-origin
            define-project-class
            %not-initialized
            type-or-uninitialized?
            unitialized?
            list-of?))

;;; Commentary:
;;;
;;; Definition of the main class <project-class> from which all other classes
;;; inherit.
;;;
;;; The main usage of this class is to generate syntax transformers for new classes:
;;;
;;;   - Constructor with Guix like syntax for fields instead of keywords
;;;
;;;   - Predicate
;;;
;;;   - Type check object slots as defined by the class
;;;
;;; Also, objects created from a class that inherit from <project-class> will
;;; percolate an origin attribute.  This is meaningful for debugging purpose.
;;;
;;; Code:


;;; Field can be left uninitialized by passing this value to #:init-value in the
;;; field definition.
(define %not-initialized
  (list 'not-initialized))

(define (unitialized? this)
  (eq? this %not-initialized))

;;; Either the slot respect TYPE? or is not initialized.
(define (type-or-uninitialized? type?)
  (lambda (this)
    (or (type? this) (unitialized? this))))

;;; Is the slot a list of TYPE?.
(define (list-of? type?)
  (define (pred this)
    (cond
     ((type? this) #t)
     ((pair? this)
      (and (type? (car this))
           (pred (cdr this))))
     ((null? this)
      #t)
     (else #f)))
  pred)

(define current-source (make-parameter '()))

(define (format-source source)
  (format #f "~a:~a:~a"
          (or (assq-ref source 'filename) "<unknown-file>")
          (or (false-if-exception (1+ (assq-ref source 'line))) "?")
          (or (assq-ref source 'column) "?")))

(define (alist->plist alist)
  (if (null? alist)
      alist
      (cons* (caar alist)
             (cadar alist)
             (alist->plist (cdr alist)))))

(define (plist->alist plist)
  (if (null? plist)
      plist
      (acons
       (car plist) (cadr plist)
       (plist->alist (cddr plist)))))

(define-public (procedure-name-or proc)
  (or (procedure-name proc) proc))

(define-class <project-class> (<class>))

(define (check-instance-slots-type cls instance)
  (for-each
   (lambda (slot-def)
     (let ((slot-type (memq #:type (slot-definition-options slot-def)))
           (slot-name (slot-definition-name slot-def)))
       (when slot-type
         (let ((slot-value (slot-ref instance slot-name))
               (slot-pred (cadr slot-type)))
           (unless (slot-pred slot-value)
             (let ((source
                    (format-source
                     (or (object-property instance #:source)
                         (current-source)))))
               (raise-exception
                (make-exception
                 (make-programming-error)
                 (make-exception-with-origin source)
                 (make-exception-with-irritants (list slot-name
                                                      (procedure-name-or slot-pred)
                                                      slot-value))
                 (make-exception-with-message
                  (format #f "Bad value of slot for instance of class ~a" cls))))))))))
   (class-slots cls)))

(define-method (make (cls <project-class>) . args)
  (let* ((alist (plist->alist args))
         (parent (assq-ref alist #:specialize)))
    (let ((instance
           (if parent
               (if (is-a? parent cls)
                   (let ((child (shallow-clone parent)))
                     (for-each (lambda (slot&value)
                                 (slot-set! child
                                            (keyword->symbol (car slot&value))
                                            (cdr slot&value)))
                               (alist-delete #:specialize alist))
                     child)
                   (raise-exception
                    (make-exception
                     (make-programming-error)
                     (make-exception-with-irritants parent)
                     (make-exception-with-message "Mismatch of types of inherited object."))))
               (next-method))))
      (check-instance-slots-type (class-of instance) instance)
      (set! (object-source-origin instance) (format-source (current-source)))
      instance)))

(define-syntax define-project-class
  (lambda (x)
    (define (type->ctor type)
      (datum->syntax type
                     (string->symbol
                      (string-delete
                       (char-set #\< #\>)
                       (symbol->string (syntax->datum type))))))
    (define (type->pred type)
      (datum->syntax type
                     (symbol-append
                      (string->symbol
                       (string-delete
                        (char-set #\< #\>)
                        (symbol->string (syntax->datum type))))
                      '?)))
    (syntax-case x ()
      ((_ type (super ...) (slot-name slot-definition ...) ...)
       (identifier? #'type)
       (with-syntax ((ctor-name (type->ctor #'type))
                     (pred-name (type->pred #'type)))
         #'(begin
             (define-class type (super ...)
               (source-origin
                #:init-value #f)
               (slot-name slot-definition ...) ...
               #:metaclass <project-class>)
             (define (pred-name x)
               (is-a? x type))
             (define-syntax ctor-name
               (lambda (x)
                 (with-ellipsis
                  :::
                  (define (name->keyword name&value)
                    (list
                     (symbol->keyword
                      (syntax->datum (car name&value)))
                     (cadr (syntax->datum name&value))))
                  (syntax-case x ()
                    ((_ (name value) :::)
                     #`(parameterize ((current-source (current-source-location)))
                         (make type
                           #,@(datum->syntax
                                  x
                                (alist->plist
                                 (map name->keyword #'((name value) :::)))))))))))))))))

(define object-source-origin
  (make-object-property))
