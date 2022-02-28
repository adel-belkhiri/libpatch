(use-modules
 (gnu packages)
 (gnu packages code)
 (gnu packages commencement)
 (gnu packages datastructures)
 (gnu packages engineering)
 (gnu packages gdb)
 (gnu packages guile)
 (gnu packages pkg-config)
 (guix packages)
 (guix licenses)
 (guix build-system gnu))

(define base-native-inputs
  (list pkg-config gcc-toolchain-11 guile-3.0))

(define libpatch
  (package
    (name "libpatch")
    (version "1.0")
    (source (string-append name version "tar.gz"))
    (build-system gnu-build-system)
    (inputs (list capstone liburcu))
    (native-inputs base-native-inputs)
    (synopsis "")
    (description "")
    (home-page "")
    (license (list gpl2))))

(package
  (inherit libpatch)
  (name "libpatch-dev")
  (native-inputs (append base-native-inputs
                     (list gdb lcov))))
