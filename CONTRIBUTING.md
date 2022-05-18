# Libpatch contributor's guide

Being an open source project, the Libpatch project welcomes contributions from
anyone. This guide walks you through the process of contributing a patch to
Libpatch.

## Getting the source code

The Libpatch project uses [Git](https://git-scm.com/) for version
control. The upstream Git repository URL is:

    https://gitlab.com/oldiob/libpatch

## Coding standard

Libpatch uses the
[Linux kernel coding style](https://www.kernel.org/doc/html/latest/process/coding-style.html).

Although the Libpatch is entirely written in C, it does contain shell and Scheme
code as well. There is no official coding standard for these languages. However,
using a style consistent with the rest of the code written in that language is
strongly encouraged.

## Creating and sending a patch

Libpatch does not have a mailing list yet.  Thus, for now the only way to
contribue to the project is by a creating a merge request on
[Gitlab](https://gitlab.com/oldiob/libpatch).

The patch's subject (the commit message's first line) should:

  * begin with an uppercase letter
  * be written in the present tense
  * _not_ exceed 72 characters in length
  * _not_ end with a period
  * be prefixed with the filename without its extension if possible
  * be prefixed with the module name if touching multiple files of a module

The commit message's body should be as detailed as possible and explain the
reasons behind the proposed change. Gitlab issue should be referenced with their
number such as `Gitlab: #19`.

Make sure to **sign-off** your submitted patches (the `-s` argument to Git's
`commit` and `format-patch` commands).  By signing-off your commits, you're
agreeing to the terms found at the end of this file under the section `Developer
Certificate of Origin`.

Please note that patches should be **as focused as possible**. Do not, for
instance, fix a bug and correct the indentation of an unrelated block of code as
part of the same patch.

## Testing a patch

It's recommend to test your changes before opening a merge requests.  Your
changes will be check by the CI under Guix for reproducibility for all Libpatch
variants and its supported architecture.  Thus, if you're using Guix as a
package manager, it's recommend to at least build the base version of Libpatch
using the script `tools/guix-build`.  You can also test your changes under
different variants of Libpatch by changing the last expression in the file
`.guix/libpatch.scm`.

# Developer Certificate of Origin

Version 1.1

Copyright (C) 2004, 2006 The Linux Foundation and its contributors.

Everyone is permitted to copy and distribute verbatim copies of this
license document, but changing it is not allowed.


Developer's Certificate of Origin 1.1

By making a contribution to this project, I certify that:

(a) The contribution was created in whole or in part by me and I
    have the right to submit it under the open source license
    indicated in the file; or

(b) The contribution is based upon previous work that, to the best
    of my knowledge, is covered under an appropriate open source
    license and I have the right under that license to submit that
    work with modifications, whether created in whole or in part
    by me, under the same open source license (unless I am
    permitted to submit under a different license), as indicated
    in the file; or

(c) The contribution was provided directly to me by some other
    person who certified (a), (b) or (c) and I have not modified
    it.

(d) I understand and agree that this project and the contribution
    are public and that a record of the contribution (including all
    personal information I submit with it, including my sign-off) is
    maintained indefinitely and may be redistributed consistent with
    this project or the open source license(s) involved.
