(define benchmark-common-include
  (string-append "-I" conf:srcdir "/benchmarks/common"))

(define* (make-benchmark directory extra-inputs extra-libs
                         #:key
                         (generate-base? #t)
                         (generate-gdb? #t)
                         (generate-dyninst? #t)
                         (generate-liteinst? #t))
  (cond-list
      (list
       ;; For Libpatch.
       (let ((source (string-append directory "/libpatch.c")))
         (c-binary
          (enabled? conf:build-benchmarks)
          (inputs (cons* source libpatch extra-inputs))
          (cppflags (list benchmark-common-include))
          (ldflags (list "-Llib" "-rdynamic" rpath))
          (libs extra-libs)
          (output (string-append directory "/for-libpatch")))))
    (generate-base?
     ;; For baseline.
     (let ((source (string-append directory "/base.c")))
       (c-binary
        (enabled? conf:build-benchmarks)
        (inputs (cons* source extra-inputs))
        (cppflags (list benchmark-common-include))
        (ldflags (list "-Llib" "-rdynamic" rpath))
        (libs extra-libs)
        (output (string-append directory "/for-base")))))
    (generate-dyninst?
     ;; For Dyninst.
     (let ((source (string-append directory "/base.c")))
       (c-binary
        (enabled? (and conf:build-benchmarks conf:has-dyninst))
        (inputs (cons source extra-inputs))
        (cppflags (list benchmark-common-include))
        (ldflags (list "-rdynamic"))
        (libs extra-libs)
        (output (string-append directory "/for-dyninst"))))
     ;; Dyninst driver.
     (let ((source (string-append directory "/dyninst.cpp")))
       (parameterize ((base-cppflags '()))
         (c++-binary
          (enabled? (and conf:build-benchmarks conf:has-dyninst))
          (inputs (list source))
          (cppflags (list benchmark-common-include))
          (external-dependencies
           (list conf:dyninst))
          (libs (list "-pthread"))
          (output (string-drop-right source 4))))))
    (generate-gdb?
     ;; For GDB.
     (let ((source (string-append directory "/base.c")))
       (c-binary
        (enabled? (and conf:build-benchmarks conf:has-gdb-inproctrace))
        (inputs (cons source extra-inputs))
        (cppflags (list benchmark-common-include))
        (ldflags (list "-linproctrace" "-rdynamic"))
        (libs extra-libs)
        (output (string-append directory "/for-gdb")))))
    (generate-liteinst?
     ;; For Liteinst
     (let ((source (string-append directory "/liteinst.cpp")))
       (parameterize ((base-cppflags '()))
         (c++-binary
          (enabled? (and conf:build-benchmarks conf:has-liteinst))
          (inputs (cons source extra-inputs))
          (external-dependencies
           (list conf:liteinst))
          (cppflags (list benchmark-common-include))
          (cflags (list "-Wno-reorder"
                        "-Wno-pointer-arith"))
          (ldflags (list "-rdynamic"))
          (output (string-append directory "/for-liteinst"))))))))

(define benchmark-dummy
  (generate-file
   (enabled? conf:build-benchmarks)
   (inputs (list "scripts/gen-dummy"))
   (output "benchmarks/dummy.s")))

(define benchmarks
  (append
   (make-benchmark "benchmarks/install-time"
                   (list benchmark-dummy)
                   '("-ldl")
                   #:generate-base? #f)
   (make-benchmark "benchmarks/memory-usage"
                   (list benchmark-dummy)
                   '("-ldl")
                   #:generate-base? #f)
   (make-benchmark "benchmarks/micro"
                   '()
                   '("-pthread" "-ldl"))
   (make-benchmark "benchmarks/throughput"
                   (list benchmark-dummy)
                   '("-pthread" "-lrt" "-ldl"))))
