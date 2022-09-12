(list (channel
       (name 'guix)
       (url "https://git.savannah.gnu.org/git/guix.git")
       (branch "master")
       (commit
        "f3130fc7d9cbfe13b7deb637c6bd9b666d0f1330")
       (introduction
        (make-channel-introduction
         "9edb3f66fd807b096b48283debdcddccfea34bad"
         (openpgp-fingerprint
          "BBB0 2DDF 2CEA F6A8 0D1D  E643 A2A0 6DF2 A33A 54FA"))))
      (channel
       (name 'old)
       (url "https://git.sr.ht/~old/guix-channel")
       (branch "master")
       (commit
        "3a806b846c399416cc2d012fc0dfd1ae1e861318")
       (introduction
        (make-channel-introduction
         "fba5d96ea99ac4a7b3ab868eab0d68b3cc7285ae"
         (openpgp-fingerprint
          "295C 0246 4AC1 92F1 FFDD  7550 FCC0 88CE 07A0 4DAE")))))
