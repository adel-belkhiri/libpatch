(define-module (tools common)
  #:use-module ((config) #:prefix conf:)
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
  (call-with-values
      (lambda ()
        (pipeline `(("ldd" ,(string-append conf:builddir "/lib/libpatch.so" ))
                    ("grep" "libasan")
                    ("cut" "-d" " " "-f" "3"))))
    (lambda (input output pids)
      (let ((asan-path (get-line input)))
        (close input)
        (close output)
        (if (eof-object? asan-path)
            #f
            asan-path)))))

(define (ld-preload-asan)
  (let ((path (get-libasan-path)))
    (when path
      (setenv*
       ("LIBPATCH_PRELOAD" path)
       ("LSAN_OPTIONS"
        (string-append "suppressions=" conf:srcdir "/.lsan-suppress.txt"))))))
