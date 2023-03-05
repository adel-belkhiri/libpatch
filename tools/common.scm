(define-module (tools common)
  #:use-module (ice-9 popen)
  #:use-module (ice-9 textual-ports)
  #:export (setenv*
            success-value
            get-libasan-path
            ld-preload-asan))

(define-syntax-rule (setenv* (name value) ...)
  (begin
    (setenv name value) ...))

(define (success-value status)
  (or (status:exit-val status)
      (status:term-sig status)))

(define (get-libasan-path)
  (let* ((port (open-input-pipe "ldd libpatch.so | grep libasan | cut -d ' ' -f 3"))
         (libasan-path (get-line port)))
    (close-port port)
    (if (eof-object? libasan-path)
        #f
        libasan-path)))

(define (ld-preload-asan)
  (let ((path (get-libasan-path)))
    (when path
      (setenv*
       ("LD_PRELOAD" path)
       ("LSAN_OPTIONS" (format #f "suppressions=~a/.lsan-suppress.txt"
                               (getcwd)))))))
