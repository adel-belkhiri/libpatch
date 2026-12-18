Guix:   [![builds.sr.ht status](https://builds.sr.ht/~old/libpatch/commits/master/guix.yml.svg)](https://builds.sr.ht/~old/libpatch/commits/master/guix.yml?)
Debian: [![builds.sr.ht status](https://builds.sr.ht/~old/libpatch/commits/master/debian.yml.svg)](https://builds.sr.ht/~old/libpatch/commits/master/debian.yml?)
Ubuntu: [![builds.sr.ht status](https://builds.sr.ht/~old/libpatch/commits/master/ubuntu.yml.svg)](https://builds.sr.ht/~old/libpatch/commits/master/ubuntu.yml?)
Arch Linux: [![builds.sr.ht status](https://builds.sr.ht/~old/libpatch/commits/master/arch.yml.svg)](https://builds.sr.ht/~old/libpatch/commits/master/arch.yml?)
Fedora Linux: [![builds.sr.ht status](https://builds.sr.ht/~old/libpatch/commits/master/fedora.yml.svg)](https://builds.sr.ht/~old/libpatch/commits/master/fedora.yml?)


# libpatch

Lightweight dynamic binary probe inserter.  Can be used for dynamic binary
instrumentation and other usages.

## Quick usage

See `examples/tutorial.c`.

## Dependencies

If you're not using Guix, then here's the list of dependencies depending on your
usage.  However, if you are using Guix, simply do:

```sh
./dev-env
```

to have a shell setup for development.

For other distros, check under `.builds` to see if there is a list of package to
install for it.

### Runtime

- capstone
- liburcu
- libdw (elfutils >= 0.158)

### Compilation

- gcc >= 8 || clang >= 8
- Guile 3
- GNU Make
- GNU objdump and awk for the linked x86-64 handler audit
- pkg-config

### Developments

- dyninst
- gdb
- git
- guix
- lcov
- lttng-ust
- perf

## Workflow

### Build system

Custom build system written in Guile.  The build system mimics GNU auto-tools with
the classic `configure`, `make`, `make install`.

### Emacs

The project can be compiled and tested from Emacs.  If you're using the package
projectile, then you're good to go.  If not, look at what `.dir-locals.el` does
and tweak it to your needs.

### Other

If you're not using Emacs, then you can still use the scripts under `scripts/`.
Some of these scripts assume that you're using Guix.  Others don't.  However,
they all require Guile 3.0.8.

