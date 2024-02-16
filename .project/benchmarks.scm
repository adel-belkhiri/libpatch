(define (make-benchmarks source extra-inputs extra-libs)
  (list
   ;; For Libpatch.
   (c-binary
    (enabled? conf:build-benchmarks)
    (inputs (cons* source libpatch extra-inputs))
    (ldflags (list "-Llib" "-rdynamic" rpath))
    (libs extra-libs)
    (output (string-drop-right source 2)))
   (let ((source (string-append
                  (string-drop-right source 2)
                  "-no-patch.c")))
     ;; For GDB.
     (c-binary
      (enabled? conf:build-benchmarks)
      (inputs (cons source extra-inputs))
      (ldflags (list "-rdynamic"))
      (libs (cons "-linproctrace" extra-libs))
      (output
       (string-replace-substring
        source
        "-no-patch.c"
        "-for-gdb"))))
   (let ((source (string-append
                  (string-drop-right source 2)
                  "-no-patch.c")))
     ;; For Dyninst.
     (c-binary
      (enabled? (and conf:build-benchmarks conf:has-dyninst))
      (inputs (cons source extra-inputs))
      (ldflags (list "-rdynamic"))
      (libs extra-libs)
      (output
       (string-replace-substring
        source
        "-no-patch.c"
        "-for-dyninst"))))
   (let ((source (string-append
                  (string-drop-right source 2)
                  "-liteinst.cpp")))
     ;; For LiteInst.
     (parameterize ((base-cppflags '()))
       (c++-binary
        (enabled? (and conf:build-benchmarks conf:has-liteinst))
        (inputs (cons source extra-inputs))
        (external-dependencies
         (list conf:liteinst))
        (cflags (list "-Wno-reorder"
                      "-Wno-pointer-arith"))
        (ldflags (list "-rdynamic"))
        (libs extra-libs)
        (output
         (string-drop-right source 4)))))))

(define* (make-benchmarks% directory extra-inputs extra-libs
                           #:key (generate-base? #t))
  (cond-list (list
              ;; For Libpatch.
              (let ((source (string-append directory "/libpatch.c" )))
                (c-binary
                 (enabled? conf:build-benchmarks)
                 (inputs (cons* source libpatch extra-inputs))
                 (ldflags (list "-Llib" "-rdynamic" rpath))
                 (libs extra-libs)
                 (output (string-append directory "/for-libpatch"))))
              ;; For Dyninst.
              (let ((source (string-append directory "/base.c")))
                (c-binary
                 (enabled? conf:build-benchmarks)
                 (inputs (cons source extra-inputs))
                 (ldflags (list "-rdynamic"))
                 (libs extra-libs)
                 (output (string-append directory "/for-dyninst"))))
              ;; For GDB.
              (let ((source (string-append directory "/base.c")))
                (c-binary
                 (enabled? conf:build-benchmarks)
                 (inputs (cons source extra-inputs))
                 (ldflags (list "-linproctrace" "-rdynamic"))
                 (libs extra-libs)
                 (output (string-append directory "/for-gdb"))))
              ;; For Liteinst
              (let ((source (string-append directory "/liteinst.cpp")))
                (parameterize ((base-cppflags '()))
                  (c++-binary
                   (enabled? (and conf:build-benchmarks conf:has-liteinst))
                   (inputs (cons source extra-inputs))
                   (external-dependencies
                    (list conf:liteinst))
                   (cflags (list "-Wno-reorder"
                                 "-Wno-pointer-arith"))
                   (ldflags (list "-rdynamic"))
                   (output (string-append directory "/for-liteinst")))))
              ;; Dyninst driver.
              (let ((source (string-append directory "/dyninst.cpp")))
                (parameterize ((base-cppflags '()))
                  (c++-binary
                   (enabled? (and conf:build-benchmarks conf:has-dyninst))
                   (inputs (list source))
                   (external-dependencies
                    (list conf:dyninst))
                   (libs (list "-pthread"))
                   (output (string-drop-right source 4))))))
    (generate-base?
     ;; For baseline.
     (let ((source (string-append directory "/base.c" )))
       (c-binary
        (enabled? conf:build-benchmarks)
        (inputs (cons* source extra-inputs))
        (ldflags (list "-Llib" "-rdynamic" rpath))
        (libs extra-libs)
        (output (string-append directory "/for-base")))))))

(define benchmark-dummy
  (generate-file
   (enabled? #t)
   (inputs (list "scripts/gen-dummy"))
   (output "benchmarks/dummy.s")))

(define benchmarks
  (append
   (make-benchmarks% "benchmarks/install-time"
                     (list benchmark-dummy)
                     '("-ldl")
                     #:generate-base? #f)
   (make-benchmarks% "benchmarks/throughput"
                     (list benchmark-dummy)
                     '("-pthread" "-lrt" "-ldl"))
   (make-benchmarks "benchmarks/memory-usage.c"
                    (list benchmark-dummy)
                    '("-ldl"))
   (make-benchmarks "benchmarks/micro.c"
                    '()
                    '("-pthread" "-ldl"))))

(define dyninst-wrappers
  (parameterize ((base-cppflags '()))
    (map
     (lambda (source)
       (c++-binary
        (enabled? conf:has-dyninst)
        (inputs (list source))
        (external-dependencies
         (list conf:dyninst))
        (libs (list "-pthread"))
        (output (string-drop-right source 4))))
     '("benchmarks/dyninst.cpp"
       "benchmarks/dyninst-memory-usage.cpp"))))
