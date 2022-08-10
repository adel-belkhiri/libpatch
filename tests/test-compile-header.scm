(use-modules
 (srfi srfi-64))

(test-begin "Compile header")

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

    (with-input-from-port src
      (lambda ()
        (unsetenv "LD_PRELOAD")
        (with-output-to-port bin
          (lambda ()
            (zero? (system* "gcc" "-I" "include" "-x" "c" "-" "-o" "/dev/stdout"))))))))

(test-end "Compile header")
