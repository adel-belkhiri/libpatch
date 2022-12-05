(list (channel
        (name 'guix)
        (url "https://git.savannah.gnu.org/git/guix.git")
        (branch "master")
        (commit
          "4016e01fdfe69694cd525c33c80bda53f8c5c4e5")
        (introduction
          (make-channel-introduction
            "9edb3f66fd807b096b48283debdcddccfea34bad"
            (openpgp-fingerprint
              "BBB0 2DDF 2CEA F6A8 0D1D  E643 A2A0 6DF2 A33A 54FA"))))
      (channel
        (name 'nonguix)
        (url "https://gitlab.com/nonguix/nonguix")
        (branch "master")
        (commit
          "25ab067f0208a1e31b558411a1c2f32d2727ee21")
        (introduction
          (make-channel-introduction
            "897c1a470da759236cc11798f4e0a5f7d4d59fbc"
            (openpgp-fingerprint
              "2A39 3FFF 68F4 EF7A 3D29  12AF 6F51 20A0 22FB B2D5"))))
      (channel
        (name 'old)
        (url "https://git.sr.ht/~old/guix-channel")
        (branch "master")
        (commit
          "f1b19bfd8a152cb29130e127eb79941882af938d")
        (introduction
          (make-channel-introduction
            "fba5d96ea99ac4a7b3ab868eab0d68b3cc7285ae"
            (openpgp-fingerprint
              "295C 0246 4AC1 92F1 FFDD  7550 FCC0 88CE 07A0 4DAE")))))
