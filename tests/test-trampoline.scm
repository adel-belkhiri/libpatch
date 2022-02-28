(include "common.scm")

(test-begin "Trampoline")

(test-assert "Architecture support generic trampoline?"
  (apply
   (if support-trampoline/generic? > =)
   (list trampoline-size/generic 0)))

(unless support-trampoline/generic?
  (test-skip 1))

(test-assert "Adding generic trampoline"
  (add-trampoline/generic
   (malloc trampoline-size/generic)))

(test-end "Trampoline")
