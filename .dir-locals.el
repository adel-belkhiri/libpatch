((nil
  . ((eval .
      (let ((root (locate-dominating-file
                   default-directory ".dir-locals.el")))
        (when root
          (let ((real-root (directory-file-name (expand-file-name root))))
            (setq-local geiser-guile-binary (concat real-root "/.geiser-guile"))
            (setq-local projectile-project-compilation-cmd
                        (concat real-root "/.projectile-compile"))
            (setq-local projectile-project-test-cmd
                        (concat real-root "/.projectile-test"))))))))
 (c-mode
  . ((eval .
     (font-lock-add-keywords nil
                        '(("\\(cast\\)(\\([a-zA-Z_$][a-zA-Z0-9_$*]*\\),"
                           (1 font-lock-keyword-face)
                           (2 font-lock-type-face)))))))
 (scheme-mode
  .
  ((indent-tabs-mode . nil)
   (eval . (put 'test-assert 'scheme-indent-function 1))
   (eval . (put 'test-error 'scheme-indent-function 1))
   (eval . (put 'test-patch-error 'scheme-indent-function 1))
   (eval . (put 'repeat 'scheme-indent-function 1))
   (eval . (put 'eval-when 'scheme-indent-function 1))
   (eval . (put 'call-with-prompt 'scheme-indent-function 1))
   (eval . (put 'test-assert 'scheme-indent-function 1))
   (eval . (put 'test-assertm 'scheme-indent-function 1))
   (eval . (put 'test-equalm 'scheme-indent-function 1))
   (eval . (put 'test-equal 'scheme-indent-function 1))
   (eval . (put 'test-eq 'scheme-indent-function 1))
   (eval . (put 'call-with-input-string 'scheme-indent-function 1))
   (eval . (put 'call-with-port 'scheme-indent-function 1))
   (eval . (put 'guard 'scheme-indent-function 1))
   (eval . (put 'lambda* 'scheme-indent-function 1))
   (eval . (put 'substitute* 'scheme-indent-function 1))
   (eval . (put 'match-glob 'scheme-indent-function 1))
   (eval . (put 'with-mutex 'scheme-indent-function 1))
   (eval . (put 'with-working-directory 'scheme-indent-function 1)))))
