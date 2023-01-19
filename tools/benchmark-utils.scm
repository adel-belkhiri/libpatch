;;; IMPORT ME.

(use-modules
 (cairo)
 (charting)
 (charting draw)
 (charting util)
 (ice-9 textual-ports)
 (srfi srfi-37))

;;; Helpers.
  (define (abort?)
    (printf "Ctrl-C pressed.  Abort benchmark? [y/N] ")
    (match (string-downcase (get-line (current-input-port)))
      ((or "y" "yes")
       #t)
      ((or "n" "no")
       #f)
      (something
       (printf "Invalid answers.\n")
       (abort?))))

(define (bytes->mega-bytes bytes)
  (/ bytes 1024 1024))

(define* (make-simple-option long-name
                             #:key
                             short-name
                             require-arg?
                             optional-arg?
                             transform identity)
  (option (if short-name
              (list short-name long-name)
              long-name)
          require-arg?
          optional-arg?
          (lambda (option name value options args)
            (values
             (acons
              (string->symbol long-name)
              (transform value)
              options)
             args))))

(define find-binary
  (let ((paths (string-split (getenv "PATH") #\:)))
    (lambda (name)
      (let/ec return
        (for-each (lambda (path)
                    (let ((try (string-append path "/" name)))
                      (when (file-exists? try)
                        (return try))))
                  paths)
        (raise-exception
         (make-exception
          (make-external-error)
          (make-exception-with-irritants name)
          (make-exception-with-message "Could not find binary in PATH")))))))

(define-syntax-rule (with-environment ((name value) ...) expr expr* ...)
  (dynamic-wind
    (lambda () (setenv name value) ...)
    (lambda () expr expr* ...)
    (lambda () (unsetenv name) ...)))

(define (make-tmpfile)
  (mkstemp "/tmp/libpatch-cpu-usage-benchmark-XXXXXX"))

(define (average data)
  (let loop ((data data)
             (acc 0)
             (N 0))
    (if (null? data)
        (/ acc N)
        (loop
         (cdr data)
         (+ acc (car data))
         (1+ N)))))

(define (standard-deviation data avg)
  (let loop ((data data)
             (acc 0)
             (N 0))
    (if (null? data)
        (sqrt (/ acc N))
        (loop
         (cdr data)
         (+ acc (expt (- (car data) avg) 2))
         (1+ N)))))

(define-syntax printf
  (syntax-rules ()
    ((_ msg)
     (display msg))
    ((_ fmt args ...)
     (format (current-output-port) fmt args ...))))

(define-syntax eprintf
  (syntax-rules ()
    ((_ msg)
     (display msg (current-error-port)))
    ((_ fmt args ...)
     (format (current-error-port) fmt args ...))))


;;; Charting.
(define PI 3.141592653589793)

(define-with-kwargs (draw-lines cr points label)
  ((@@ (charting draw) with-color-for-series)
   cr label
   (let ((points (sort points
                       (lambda (a b)
                         (< (car a) (car b))))))
     (cairo-new-path cr)
     (for-each (lambda (point)
                 (cairo-line-to cr (car point) (cdr point)))
               points)
     (cairo-stroke cr)

     (for-each (lambda (point)
                 (cairo-arc cr (car point) (cdr point) 2 0 (* 2 PI))
                 (cairo-fill cr))
               points)
     (cairo-close-path cr))))

(define-with-kwargs (fill-point cr x y label)
  "Draw a point at the current position."
  ((@@ (charting draw) with-color-for-series)
   cr label
   (cairo-new-path cr)
   (cairo-arc cr x y 2 0 (* 2 (@@ (charting draw) *pi*)))
   (cairo-close-path cr)
   (cairo-fill cr)))

(define *series-avg* '())
(define *series-sd* '())

(define (reset-series!)
  (reset-colors!)
  (set! *series-avg* '())
  (set! *series-sd* '()))

(define (&unknown-serie! series)
  (raise-exception
   (make-exception
    (make-programming-error)
    (make-exception-with-irritants series)
    (make-exception-with-message
     "Unknown series."))))

(define color-for-series (@@ (charting draw) color-for-series))

(define (avg-for-series series)
  (or
   (assoc-ref *series-avg* series)
   (&unknown-serie! series)))

(define (sd-for-series series)
  (or
   (assoc-ref *series-sd* series)
   (&unknown-serie! series)))

(define (add-series-avg+sd series avg sd)
  (set! *series-avg*
        (assoc-set! *series-avg* series avg))
  (set! *series-sd*
        (assoc-set! *series-sd* series sd)))

(define show-text (@@ (charting draw) show-text))

(define* (make-sensible-ticks min max #:optional log-base (max-count 20))
  (cond
   (log-base
    (let ((logn (lambda (n) (/ (log n) (log log-base))))
          (exptn (lambda (n) (expt log-base n))))
      (let lp ((x (ceiling (logn min))))
        (if (< x (logn max))
            (cons (exptn x) (lp (1+ x)))
            '()))))
   (else
    (let ((range (- max min)))
      (let lp ((step (/ (expt 10 (ceiling (log10 range))) 100)))
        (if (> (/ range step) max-count)
            (lp (* step 2))
            (make-uniform-ticks (* step (ceiling/ min step)) max step)))))))

(define (make-uniform-ticks min max step)
  (let lp ((pos min) (out '()))
    (if (> pos max)
        (reverse! out)
        (lp (+ pos step)
            (cons pos out)))))

(define-with-kwargs (text-measurer (family "Bitstream Vera Sans")
                                   (size 10))
  (lambda (text)
    (if text
        (let ((cr (cairo-create (cairo-image-surface-create 'argb32 100 100))))
          (cairo-select-font-face cr family 'normal 'normal)
          (cairo-set-font-size cr size)
          (inexact->exact
           (round (cairo-text-extents:width (cairo-text-extents cr text)))))
        0)))


(define-syntax-rule (with-move-to cr x y body ...)
  (begin
    (cairo-move-to cr x y)
    body ...))

(define-syntax-rule (with-current-point cr x y body ...)
  (call-with-values (lambda () (cairo-get-current-point cr))
    (lambda (x y) body ...)))

(define-syntax-rule (with-font-size cr s body ...)
  (with-cairo cr
              (cairo-set-font-size cr s)
              body ...))

(define-syntax-rule (with-cairo cr body ...)
  (begin
    (cairo-save cr)
    (call-with-values (lambda () body ...)
      (lambda vals
        (cairo-restore cr)
        (apply values vals)))))

(define-syntax-rule (with-color cr color body ...)
  (with-cairo cr
              (apply cairo-set-source-rgb cr
                     (map
                      (lambda (x) (/ x 255.0))
                      (let ((c color))
                        (assoc-ref (@@ (charting draw) *palette*) c))))
              body ...))

(define (rel-rectangle cr width height)
  (cairo-rel-line-to cr width 0)
  (cairo-rel-line-to cr 0 height)
  (cairo-rel-line-to cr (- width) 0)
  (cairo-rel-line-to cr 0 (- height)))

(define (filled-rectangle cr width height stroke fill)
  (rel-rectangle cr width height)
  (with-color cr fill
              (cairo-fill-preserve cr))
  (with-color cr stroke
              (cairo-stroke cr)))

(define (filled-rectangle/1 cr width height stroke fill)
  (let ((line-width (cairo-get-line-width cr)))
    (cairo-rel-move-to cr (/ line-width 2) (/ line-width 2))
    (filled-rectangle cr (- width line-width)
                      (- height line-width)
                      stroke fill)))


(define* (default-formatter value #:optional (precision 0))
  (cond
   ((and (exact? value) (integer? value))
    (number->string value))
   ((zero? value)
    "0")
   (else
    (let ((order (inexact->exact (floor (log10 (abs value))))))
      (cond
       ((>= order precision)
        ;; integer
        (number->string (inexact->exact (round value))))
       ((>= order -1)
        ;; decimal
        (format #f "~,vf" (- precision order) value))
       (else
        ;; scientific
        (format #f "~,v,,,,,'ee" (1- precision) value)))))))

(define-with-kwargs (my/draw-legend cr expand-right? expand-down?
                                    measure-only? (text-height 12)
                                    (draw-outlines? #t)
                                    (draw-background? #t)
                                    (text-measurer
                                     (lambda (size)
                                       (lambda (text)
                                         (with-cairo cr
                                                     (cairo-set-font-size
                                                      cr (or size text-height))
                                                     (cairo-text-width cr text)))))
                                    (series-list '()))
  "Draw a legend.

@var{series-list} is expected to be a list of series names. The
@var{cr} is expected to be positioned at one of the corners of
the legend; @var{expand-right?} and @var{expand-down?} control which way
the legend will be rendered."
  (let* ((box-width text-height)
         (padding 5)
         (spacing (/ text-height 2))
         (names (map (lambda (series)
                       (format #f "~a ~,2f ± ~,2f"
                               series
                               (avg-for-series series)
                               (sd-for-series series)))
                     series-list))
         (text-width (apply max (map (text-measurer text-height) names)))
         (total-width (+ (* 2 padding) box-width spacing text-width))
         (num-series (length series-list))
         (total-height (+ (* 2 padding) (* (- num-series 1) spacing)
                          (* num-series text-height))))
    (cond
     (measure-only?
      (values total-width total-height))
     (else
      (with-current-point
       cr basex basey
       (cairo-rel-move-to cr (if expand-right? 0 (- total-width))
                          (if expand-down? (- total-height) 0))
       (when draw-background?
         (filled-rectangle/1 cr total-width total-height
                             "Gray 800" "Gray 100"))
       (let lp ((x (+ basex (if expand-right?
                                padding
                                (- (- total-width padding)))))
                (y (+ basey (if expand-down?
                                (- padding)
                                (- total-height padding))))
                (series-list series-list)
                (names names))
         (cond
          ((not (null? series-list))
           (let ((series (car series-list)))
             (cairo-move-to cr x (- y box-width))
             (if draw-outlines?
                 (filled-rectangle/1 cr box-width box-width
                                     "Gray 800"
                                     (color-for-series series))
                 (begin
                   (rel-rectangle cr box-width box-width)
                   (with-color cr (color-for-series series)
                               (cairo-fill cr))))
             (cairo-move-to cr (+ x box-width spacing) (- y text-height))
             (with-font-size cr text-height
                             (show-text cr (car names) 'left)))
           (lp x (- y text-height spacing) (cdr series-list) (cdr names))))))))))

(define-with-kwargs (my/make-scatter-plot
                     title
                     data
                     write-to-png
                     plot-avg&sd?
                     fill-points?
                     (test-spacing 24)
                     (chart-height 300)
                     (chart-width 400)
                     (min-x 0)
                     (max-x #f)
                     (min-y 0)
                     (max-y #f)
                     (log-x-base #f)
                     (log-y-base #f)
                     (chart-params '())
                     (legend-params '())
                     (x-axis-label "")
                     (y-axis-label "")
                     (x-ticks #f)
                     (y-ticks #f)
                     (tick-label-formatter default-formatter))
  "Make a scatter plot.

A scatter plot shows a number of series as individual points.

The format of @var{data} is defined as follows:

@example
 ((@var{series} (@var{x} . @var{y}) ...) ...)
@end example

@var{series} should be a string.  @var{x} and @var{y} should be numbers.

This function returns the cairo surface. By default, make-chart
will create an image surface, but you may override this by
passing a @code{#:make-surface} function in the
@var{chart-params}. In this way you can render charts to any
surface supported by Cairo, e.g. PS, PDF, SVG, GDK, etc.

The #:write-to-png option will write the chart out to the PNG file
that you name.

An example invocation might look like:

@example
 (make-scatter-plot
  \"MPG for cars\"
  '((\"ford\" (1 . 2) (2 . 3))
    (\"opel\" (1.2 . 3.5) (4.5 . 1)))
  #:write-to-png \"/tmp/graph.png\")
@end example"
  (let* ((datum-folder (lambda (f cxr)
                         (lambda (series seed)
                           (fold (lambda (pair seed)
                                   (f (cxr pair) seed))
                                 seed (cdr series)))))
         (num-series (length data))
         (series-names (map car data))
         (max-x* (fold (datum-folder max car) 0 data))
         (min-x* (fold (datum-folder min car) max-x* data))
         (max-y* (fold (datum-folder max cdr) 0 data))
         (min-y* (fold (datum-folder min cdr) max-y* data))
         (min-y (or min-y (max (- min-y* (* 1/6 (- max-y* min-y*))) 0)))
         (max-y (or max-y (+ max-y* (* 1/6 (- max-y* min-y*)))))
         (min-x (or min-x (max (- min-x* (* 1/6 (- max-x* min-x*))) 0)))
         (max-x (or max-x (+ max-x* (* 1/6 (- max-x* min-x*)))))
         (width (- max-x min-x))
         (height (- max-y min-y))
         (translate-x (if log-x-base
                          (lambda (x)
                            (* (/ (log (- x min-x)) (log width)) chart-width))
                          (lambda (x)
                            (* (/ (- x min-x) width) chart-width))))
         (translate-y (if log-y-base
                          (lambda (y)
                            (* (/ (log (- y min-y)) (log height)) chart-height))
                          (lambda (y)
                            (* (/ (- y min-y) height) chart-height))))
         (width-scale (/ chart-width width))
         (height-scale (/ chart-height height))
         (xticks-unscaled (or x-ticks
                              (make-sensible-ticks min-x max-x log-x-base)))
         (xticks (map translate-x xticks-unscaled))
         (xtick-labels (map (lambda (x pos) (cons (tick-label-formatter x) pos))
                            xticks-unscaled xticks))
         (yticks-unscaled (or y-ticks
                              (make-sensible-ticks min-y max-y log-y-base)))
         (yticks (map translate-y yticks-unscaled))
         (ytick-labels (map (lambda (y pos) (cons (tick-label-formatter y) pos))
                            yticks-unscaled yticks))
         (legend-drawer (if plot-avg&sd? my/draw-legend draw-legend))
         (legend-dimensions
          (call-with-values (lambda ()
                              (apply legend-drawer
                                     #f #:measure-only? #t
                                     #:series-list (map car data)
                                     #:text-measurer
                                     (lambda (size)
                                       (text-measurer #:size size))
                                     legend-params))
            cons))
         (cr (apply make-chart title chart-height chart-width
                    #:y-axis-ticks yticks #:y-axis-tick-labels ytick-labels
                    #:x-axis-ticks xticks #:x-axis-tick-labels xtick-labels
                    #:x-axis-label x-axis-label
                    #:y-axis-label y-axis-label
                    #:padding-right (car legend-dimensions)
                    #:x-axis-tick-mode 'grid
                    chart-params)))

    (for-each
     (match-lambda
       ((series (x . y) ...)
        (for-each (lambda (x y)
                    ((if fill-points? fill-point draw-point)
                     cr (translate-x x) (translate-y y) series))
                  x y)))
     data)

    (with-move-to
     cr (+ chart-width 5) (- chart-height 5)
     (apply legend-drawer
            cr #t #t #:series-list (map car data)
            #:draw-outlines? #f #:draw-background? #f
            legend-params))

    (if write-to-png
        (cairo-surface-write-to-png (cairo-get-target cr) write-to-png))
    (cairo-get-target cr)))

(define-with-kwargs (my/make-scatter-plot/line
                     title
                     data
                     write-to-png
                     (chart-height 300)
                     (chart-width 400)
                     (min-x 0)
                     (max-x #f)
                     (min-y 0)
                     (max-y #f)
                     (log-x-base #f)
                     (log-y-base #f)
                     (chart-params '())
                     (legend-params '())
                     (x-axis-label "")
                     (y-axis-label "")
                     (x-ticks #f)
                     (y-ticks #f)
                     (tick-label-formatter default-formatter))
  "Make a scatter plot.

A scatter plot shows a number of series as individual points.

The format of @var{data} is defined as follows:

@example
 ((@var{series} (@var{x} . @var{y}) ...) ...)
@end example

@var{series} should be a string.  @var{x} and @var{y} should be numbers.

This function returns the cairo surface. By default, make-chart
will create an image surface, but you may override this by
passing a @code{#:make-surface} function in the
@var{chart-params}. In this way you can render charts to any
surface supported by Cairo, e.g. PS, PDF, SVG, GDK, etc.

The #:write-to-png option will write the chart out to the PNG file
that you name.

An example invocation might look like:

@example
 (make-scatter-plot
  \"MPG for cars\"
  '((\"ford\" (1 . 2) (2 . 3))
    (\"opel\" (1.2 . 3.5) (4.5 . 1)))
  #:write-to-png \"/tmp/graph.png\")
@end example"
  (let* ((datum-folder (lambda (f cxr)
                         (lambda (series seed)
                           (fold (lambda (pair seed)
                                   (f (cxr pair) seed))
                                 seed (cdr series)))))
         (num-series (length data))
         (series-names (map car data))
         (max-x* (fold (datum-folder max car) 0 data))
         (min-x* (fold (datum-folder min car) max-x* data))
         (max-y* (fold (datum-folder max cdr) 0 data))
         (min-y* (fold (datum-folder min cdr) max-y* data))
         (min-y (or min-y (max (- min-y* (* 1/6 (- max-y* min-y*))) 0)))
         (max-y (or max-y (+ max-y* (* 1/6 (- max-y* min-y*)))))
         (min-x (or min-x (max (- min-x* (* 1/6 (- max-x* min-x*))) 0)))
         (max-x (or max-x (+ max-x* (* 1/6 (- max-x* min-x*)))))
         (width (- max-x min-x))
         (height (- max-y min-y))
         (translate-x (if log-x-base
                          (lambda (x)
                            (* (/ (log (- x min-x)) (log width)) chart-width))
                          (lambda (x)
                            (* (/ (- x min-x) width) chart-width))))
         (translate-y (if log-y-base
                          (lambda (y)
                            (* (/ (log (- y min-y)) (log height)) chart-height))
                          (lambda (y)
                            (* (/ (- y min-y) height) chart-height))))
         (width-scale (/ chart-width width))
         (height-scale (/ chart-height height))
         (xticks-unscaled (or x-ticks
                              (make-sensible-ticks min-x max-x log-x-base)))
         (xticks (map translate-x xticks-unscaled))
         (xtick-labels (map (lambda (x pos) (cons (tick-label-formatter x) pos))
                            xticks-unscaled xticks))
         (yticks-unscaled (or y-ticks
                              (make-sensible-ticks min-y max-y log-y-base)))
         (yticks (map translate-y yticks-unscaled))
         (ytick-labels (map (lambda (y pos) (cons (tick-label-formatter y) pos))
                            yticks-unscaled yticks))
         (legend-dimensions
          (call-with-values (lambda ()
                              (apply draw-legend #f #:measure-only? #t
                                     #:series-list (map car data)
                                     #:text-measurer
                                     (lambda (size)
                                       (text-measurer #:size size))
                                     legend-params))
            cons))
         (cr (apply make-chart title chart-height chart-width
                    #:y-axis-ticks yticks #:y-axis-tick-labels ytick-labels
                    #:x-axis-ticks xticks #:x-axis-tick-labels xtick-labels
                    #:x-axis-label x-axis-label
                    #:y-axis-label y-axis-label
                    #:padding-right (car legend-dimensions)
                    #:x-axis-tick-mode 'grid
                    chart-params)))

    (for-each
     (match-lambda
       ((series (x . y) ...)
        (draw-lines cr
                    (map cons
                         (map translate-x x)
                         (map translate-y y))
                    series)))
     data)

    (with-move-to
     cr (+ chart-width 5) (- chart-height 5)
     (apply draw-legend cr #t #t #:series-list (map car data)
            #:draw-outlines? #f #:draw-background? #f
            legend-params))

    (if write-to-png
        (cairo-surface-write-to-png (cairo-get-target cr) write-to-png))
    (cairo-get-target cr)))

;;; Formatters.
(define (print-benchmark/json path data)
  (use-modules (json))
  (call-with-output-file path
    (cut scm->json data <> #:pretty #t)))
