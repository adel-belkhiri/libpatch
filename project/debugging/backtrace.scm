(define-module (project debugging backtrace)
  #:use-module (ice-9 format)
  #:use-module (ice-9 textual-ports)
  #:use-module (srfi srfi-26)
  #:use-module (system vm debug)
  #:use-module (system vm frame)
  #:use-module (system vm program)
  #:export (print-backtrace))

(define (frame-source frame)
  (let ((ip (frame-instruction-pointer frame)))
      (and=> (find-source-for-addr ip)
         (lambda (source)
           ;; FIXME: absolute or relative address?
           (cons* 0
                  (source-file source)
                  (source-line source)
                  (source-column source))))))

(define (format-source source)
  (if source
      (format #f "~a:~d:~d"
              (source:file source)
              (source:line-for-user source)
              (source:column source))
      '<unknown>))

(define (read-file-lines path linum around)
  (let ((min-linum (max 0 (- linum around)))
        (max-linum (+ linum around)))
                                        ;    (throw 'foo min-linum linum max-linum)
    (false-if-exception
     (call-with-input-file path
       (lambda (port)
         (let lp ((k 0)
                  (lines '()))
           (let ((line (get-line port)))
             (cond
              ((eof-object? line) (reverse lines))
              ((> k max-linum)
               (reverse lines))
              ((< k min-linum)
               (lp (1+ k) lines))
              (else (lp (1+ k) (cons line lines)))))))))))

(define (frame-lines frame around)
  (or
   (and=> (frame-source frame)
          (lambda (source)
            (let ((file (source:file source))
                  (linum (source:line source)))
              (and linum file
                   (and=> (%search-load-path file)
                          (cut read-file-lines <> linum around))))))
   '()))

(define (print-frame index frame port indent around)
  (display (make-string indent #\space) port)
  (format port "#~d ~a at ~a\n"
          index
          (frame-call-representation frame #:top-frame? (zero? index))
          (format-source (frame-source frame)))
  (let ((lines (frame-lines frame around))
        (column (and=> (frame-source frame) source:column))
        (linum (and=> (frame-source frame) source:line-for-user)))
    (when linum
      (let lp ((k (max 0 (- linum around)))
               (lines lines))
        (unless (null? lines)
          (let ((line (car lines)))
            (display (make-string indent #\space) port)
            (if (= k linum)
                (display ">" port)
                (display " " port))
            (display " " port)
            (format port "~5d" k)
            (display line port)
            (newline port)
            (lp (1+ k) (cdr lines))))))))

(define* (print-backtrace stack
                          #:key
                          (port (current-error-port))
                          (until #f)
                          (indent 0))
  (define continue?
    (if (program? until)
        (let* ((range (program-address-range until))
               (start (car range))
               (end (cdr range)))
          (lambda (frame)
            (let ((ip (frame-instruction-pointer frame)))
              (not
               (and
                (<= start ip) end (< ip end))))))
        (const #t)))
  (parameterize ((current-output-port port))
    (catch #t
      (lambda ()
        (display "Traceback (most recent call first):\n" port)
        (let lp ((index 0)
                 (frame (stack-ref stack 0)))
          (when frame
            (print-frame index frame port indent 3)
            (when (continue? frame)
              (lp (1+ index) (frame-previous frame))))))
      (lambda (key . args)
        (print-exception port #f key args)))))
