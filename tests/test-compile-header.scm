(define-module (tests test-compile-header)
  #:use-module ((config) #:prefix conf:)
  #:use-module (project libpatch tools invoke)
  #:use-module (srfi srfi-64))

(test-begin "Compile header" 1)

(test-assert "Compile header"
  (begin
    (define src (tmpfile))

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
          (system* conf:CC "-x" "c" "-" "-o" "/dev/null")))))))

(test-end "Compile header")
