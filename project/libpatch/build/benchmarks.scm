(define-module (project libpatch build benchmarks)
  #:use-module ((config) #:prefix conf:)
  #:use-module (project build c)
  #:use-module (project build simple)
  #:use-module (project libpatch build libraries)
  #:use-module (project utils list)
  #:export (benchmarks))

(define benchmark-common-include
  (list
   (string-append "-I" conf:srcdir "/benchmarks/common")))

(define* (make-benchmark directory extra-inputs extra-libs
                         #:key
                         (generate-base? #t)
                         (generate-frida-gum? #t)
                         (generate-gdb? #t)
                         (generate-libpatch? #t)
                         (generate-dyninst? #t)
                         (generate-liteinst? #t))
  (cond-list '()
    (generate-libpatch?
     ;; For Libpatch.
     (let ((source (string-append directory "/libpatch.c")))
       (c-binary
        (enabled? conf:build-benchmarks)
        (inputs (cons* source libpatch extra-inputs))
        (cppflags (list benchmark-common-include))
        (ldflags (list "-rdynamic"))
        (libs extra-libs)
        (output (string-append directory "/for-libpatch")))))
    (generate-base?
     ;; For baseline.
     (let ((source (string-append directory "/base.c")))
       (c-binary
        (enabled? conf:build-benchmarks)
        (inputs (cons* source extra-inputs))
        (cppflags (list benchmark-common-include))
        (ldflags (list "-rdynamic"))
        (libs extra-libs)
        (output (string-append directory "/for-base")))))
    (generate-dyninst?
     ;; For Dyninst.
     (let ((source (string-append directory "/dyninst.c")))
       (c-binary
        (enabled? (and conf:build-benchmarks conf:has-dyninst))
        (inputs (cons source extra-inputs))
        (cppflags (list benchmark-common-include))
        (ldflags (list "-rdynamic"))
        (libs extra-libs)
        (output (string-append directory "/for-dyninst"))))
     ;; Dyninst driver.
     (let ((source (string-append directory "/dyninst-driver.cpp")))
       (c++-binary
        (enabled? (and conf:build-benchmarks conf:has-dyninst))
        (inputs (list source))
        (cppflags (list benchmark-common-include))
        (cxxflags '("-Wno-calloc-transposed-args"))
        (external-dependencies
         (list conf:dyninst))
        (libs (list "-pthread"))
        (output (string-drop-right source 4)))))
    (generate-gdb?
     ;; For GDB.
     (let ((source (string-append directory "/gdb.c")))
       (c-binary
        (enabled? (and conf:build-benchmarks conf:has-gdb-inproctrace))
        (inputs (cons source extra-inputs))
        (cppflags (list benchmark-common-include))
        (ldflags (list "-linproctrace" "-rdynamic"))
        (libs extra-libs)
        (output (string-append directory "/for-gdb")))))
    (generate-frida-gum?
     ;; For Frida-gum.
     (let ((source (string-append directory "/frida-gum.c")))
       (c-binary
        (enabled? (and conf:build-benchmarks conf:has-frida-gum))
        (inputs (cons source extra-inputs))
        (external-dependencies
         (list conf:frida-gum-1.0))
        (cppflags (list benchmark-common-include))
        (ldflags (list "-rdynamic"))
        (libs extra-libs)
        (output (string-append directory "/for-frida-gum")))))
    (generate-liteinst?
     ;; For Liteinst
     (let ((source (string-append directory "/liteinst.cpp")))
       (c++-binary
        (enabled? (and conf:build-benchmarks conf:has-liteinst))
        (inputs (cons source extra-inputs))
        (external-dependencies
         (list conf:liteinst))
        (cppflags (list benchmark-common-include))
        (cxxflags (list "-Wno-reorder"
                        "-Wno-pointer-arith"))
        (ldflags (list "-rdynamic"))
        (output (string-append directory "/for-liteinst")))))))

(define benchmark-dummy
  (simple-buildable
   (enabled? conf:build-benchmarks)
   (inputs (list "scripts/gen-dummy"))
   (output "benchmarks/dummy.s")))

(define benchmarks
  (append
   (make-benchmark "benchmarks/install-time"
                   (list benchmark-dummy)
                   '("-ldl")
                   #:generate-base? #f)
   (make-benchmark "benchmarks/latency"
                   (list benchmark-dummy)
                   '("-pthread" "-lrt" "-ldl"))
   (make-benchmark "benchmarks/memory-usage"
                   (list benchmark-dummy)
                   '("-ldl")
                   #:generate-base? #f)
   (make-benchmark "benchmarks/micro"
                   '()
                   '("-pthread" "-ldl"))
   (make-benchmark "benchmarks/xmm-skip"
                   '()
                   '("-pthread" "-lrt" "-ldl")
                   #:generate-base? #f
                   #:generate-frida-gum? #f
                   #:generate-gdb? #f
                   #:generate-dyninst? #f
                   #:generate-liteinst? #f)
   (make-benchmark "benchmarks/throughput"
                   (list benchmark-dummy)
                   '("-pthread" "-lrt" "-ldl"))
   (list
    (c++-binary
     (enabled? (and conf:build-benchmarks conf:has-liteinst))
     (inputs (list "benchmarks/integrity/liteinst.cpp"))
     (external-dependencies
      (list conf:liteinst))
     (cxxflags (list
                "-O2"
                "-Wno-reorder"
                "-Wno-pointer-arith"))
     (ldflags (list "-rdynamic"))
     (library? #t)
     (output "benchmarks/integrity/libliteinst-integrity.so"))
    (c-binary
     (enabled? (and conf:build-benchmarks conf:has-frida-gum))
     (inputs (list "benchmarks/integrity/frida-gum.c"))
     (external-dependencies
      (list conf:frida-gum-1.0))
     (cflags (list "-O2"))
     (ldflags (list "-rdynamic"))
     (library? #t)
     (output "benchmarks/integrity/libfrida-gum-integrity.so"))
    (c++-binary
     (enabled? (and conf:build-benchmarks conf:has-dyninst))
     (inputs (list "benchmarks/integrity/dyninst-driver.cpp"))
     (cppflags (list benchmark-common-include))
     (cxxflags '("-O2" "-Wno-calloc-transposed-args"))
     (external-dependencies
      (list conf:dyninst))
     (libs (list "-pthread"))
     (output "benchmarks/integrity/dyninst-driver")))))
