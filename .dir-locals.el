((nil
  . ((eval . (defvar geiser-guile-init-file ".geiser"))))
 (c-mode
  .
  ((projectile-project-compilation-cmd . "./tools/compile")
   (projectile-project-test-cmd . "./tools/run-all-tests")))
 (scheme-mode
  .
  ((indent-tabs-mode . nil)
   (projectile-project-test-cmd . "./tools/run-all-tests")
   (eval . (put 'test-assert 'scheme-indent-function 1))
   (eval . (put 'test-error 'scheme-indent-function 1))
   (eval . (put 'test-patch-error 'scheme-indent-function 1))
   (eval . (put 'repeat 'scheme-indent-function 1)))))
