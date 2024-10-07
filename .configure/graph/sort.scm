;;; SPDX-FileCopyrightText: 2024 Olivier dion <odion@efficios.com>
;;; SPDX-License-Identifier: SPDX-License-Identifier: GPL-3.0-only

(define-module (.configure graph sort)
  #:use-module (srfi srfi-1)
  #:use-module (srfi srfi-26)
  #:use-module (srfi srfi-43)
  #:use-module (ice-9 control)
  #:use-module (ice-9 exceptions)
  #:export (topological-sort))

(define* (hashq-merge! table key value merge #:optional default)
  (hashq-set! table key
              (merge value (hashq-ref table key default))))

(define (graph->hash-table graph)
  (let ((table (make-hash-table)))
    (for-each
     (lambda (node+dependencies)
       (hashq-merge! table
                     (car node+dependencies)
                     (cdr node+dependencies)
                     (cut lset-union eq? <> <>)
                     '()))
     graph)
    table))

(define (cycle-details graph head)
  (let/ec return
    (define (check-for-cycle node path)
      (for-each
       (lambda (dependency)
         (when (eq? head dependency)
           (return (reverse (cons node path))))
         (check-for-cycle dependency (cons node path)))
       (hashq-ref graph node '())))
    (check-for-cycle head '())))

(define (visit-graph graph proc . states)
  (define visited (make-hash-table))
  (define (visit-node head node states)
    (cond
     ((hashq-ref visited node) states)
     (else
      (hashq-set! visited node #t)
      (apply proc node
             (fold
              (lambda (dependency states)
                (when (eq? dependency head)
                  (raise-exception
                   (make-exception
                    (make-exception-with-origin
                     (cycle-details graph head))
                    (make-exception-with-irritants
                     (list head node))
                    (make-exception-with-message
                     "graph has circular dependency"))))
                (visit-node head dependency states))
              states (hashq-ref graph node '()))))))
  (hash-fold
   (lambda (node dependencies states)
     (visit-node node node states))
   states
   graph))

(define (%canonicalize-graph graph node-count index-table)
  (define node-vector
    (hash-fold
     (lambda (key index vector)
       (vector-set! vector index key)
       vector)
     (make-vector node-count)
     index-table))
  (define dependencies-vector
    (vector-unfold
     (lambda (k)
       (hashq-ref graph (vector-ref node-vector k) '()))
     (vector-length node-vector)))
  (values node-vector dependencies-vector index-table))

(define (canonicalize-graph graph)
  "Given GRAPH of the form '((node dependencies ...) ...), return two values.
First, the vector of nodes of the form #(node ...).
Second, the dependencies vector form #((dependencies ...) ...).

Example:
scheme@(guile-user)> (canonicalize-graph '((a b c) (e a)))
$1 = #(b c a e)
$2 = #(() () (b c) (a))
"
  (let* ((table (graph->hash-table graph))
         (index-table
          (visit-graph table
                       (lambda (node k indexes)
                         (hashq-set! indexes node k)
                         (list (1+ k) indexes))
                       0 (make-hash-table))))
    (%canonicalize-graph table (car index-table) (cadr index-table))))

(define (%topological-sort nodes edges index-table)
  (define schedule
    (make-vector (vector-length nodes) '()))
  (define visited
    (make-vector (vector-length nodes) -2))
  (define (node->schedule-index node)
    (vector-ref visited (hashq-ref index-table node)))
  (define (find-node-schedule-index dependencies)
    (1+ (apply max -1 (map node->schedule-index dependencies))))
  (define (visit-node node k)
    (let* ((dependencies (vector-ref edges k))
           (schedule-index (find-node-schedule-index dependencies)))
      (vector-set! visited k schedule-index)
      (vector-set! schedule schedule-index
                   (cons node (vector-ref schedule schedule-index)))
      schedule-index))
  (vector-copy schedule 0
               (1+ (vector-fold
                    (lambda (k max-schedule node)
                      (max (visit-node node k)
                           max-schedule))
                    0
                    nodes))))

(define (topological-sort graph success failure)
  (with-exception-handler
      failure
    (lambda ()
      (success
       (call-with-values (lambda () (canonicalize-graph graph))
         %topological-sort)))))
