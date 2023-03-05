(define-module (.configure oop)
  #:use-module (ice-9 exceptions)
  #:use-module (oop goops)
  #:use-module (srfi srfi-1)
  #:export (<configure-class>
            object-source-origin
            define-configure-class))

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

(define-class <configure-class> (<class>))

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

(define-method (make (cls <configure-class>) . args)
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

(define-syntax define-configure-class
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
               #:metaclass <configure-class>)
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
