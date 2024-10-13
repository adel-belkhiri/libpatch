(use-modules
 ((config) #:prefix conf:)
 (srfi srfi-64)
 (tools invoke))

(test-begin "Compile header" 1)

(test-assert "Compile header"
  (begin
    (define src (tmpfile))
    (define bin (tmpfile))

    (format src "
#include <libpatch/patch.h>

int main(void)
{
  return 0;
}
")
    (force-output src)
    (seek src 0 SEEK_SET)

    (zero?
     (success-value
      (with-input-from-port src
        (lambda ()
          (unsetenv "LD_PRELOAD")
          (with-output-to-port bin
            (lambda ()
              (system* conf:CC "-x" "c" "-" "-o" "/dev/stdout")))))))))

(test-end "Compile header")
