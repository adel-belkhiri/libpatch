;; SPDX-License-Identifier: GPL-3.0-or-later
;;
;; Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
;;
;; Commentary:
;;
;; Some symbols have the same address and we don't want to instrument the same
;; function twice!  Thus, we skip some symbols.  We also keep a single symbol
;; for every address and a single address per symbol.
;;
;; Finally, some symbols are in the .init or .fini section.  These are currently
;; not resolved by libpatch, so we only take symbols from the .text section.
;;
;; Code:

use-modules
  . (ice-9 optargs)
  . (ice-9 pretty-print)

process instrumenter
  synopsis "Compile the instrumenter for coverage."
  packages "gcc-toolchain" "libpatch-workflow" "pkg-config"
  inputs : file "instrumenter.c"
  outputs : file "instrumenter"
  # {
    CPPFLAGS="$(pkg-config --cflags-only-I libpatch)"
    CFLAGS="-O2 -g -Wall -Wextra $(pkg-config --cflags-only-other libpatch)"
    LDFLAGS="-shared -fPIC $(pkg-config --libs-only-L libpatch)"
    LIBS="$(pkg-config --libs-only-l libpatch)"
    gcc $CPPFLAGS $CFLAGS $LDFLAGS -o {{outputs}} {{inputs}} $LIBS
  }

process list-symbols (with package
                      #:key (debug-file (string-append package ".debug"))
                            (work-dir (file package))
                      #:allow-other-keys)
  synopsis "List all symbols of an executable."
  description "Given a PACKAGE, returns the list of symbols in file matching \
  DEBUG-FILE."
  packages "coreutils" "elfutils:bin" "findutils" "gawk"
      string-append package ":debug"
  inputs : file "filter-symbols.awk"
  outputs
    . list:
    file work-dir / "symbol-list.txt"
    . of:
    file work-dir / "symbol-of.txt"
  # {
      debug_info=$(find -L $_GWL_PROFILE/lib/debug -name "{{debug-file}}" | head -1)

      mkdir -p {{work-dir}}

      echo $(basename --suffix=.debug $debug_info) > {{outputs:of}}

      eu-nm --format=sysv $debug_info | \
      awk --field-separator='|' --file=filter-symbols.awk | \
      sort | uniq > {{outputs:list}}
  }


process start-tracing-session
   synopsis "Prepare tracing session."
   packages "lttng-tools"
   outputs : file "coverage-trace"
   # {
      rm -rf {{outputs}}
      lttng create --output={{outputs}}
      lttng enable-channel --userspace --buffers-pid --userspace channel0
      lttng enable-event --userspace --channel=channel0 "libpatch:x86_64_patch"
      lttng start
   }

process instrument-package (with package
                            #:key (launch-command package)
                                  (work-dir (file package))
                            #:allow-other-keys)
  synopsis "Instrument a package."
  description "Given a PACKAGE and a list of
  symbols compute the coverage results by runnning LAUNCH-COMMAND."
  packages
    list
       . "coreutils"
       . "lttng-tools"
       . package
       string-append package ":debug"
  inputs
    . instrumenter:
    file "instrumenter"
    . trace:
    file "coverage-trace"
    . symbols:
    file work-dir / "symbol-list.txt"
    . of:
    file work-dir / "symbol-of.txt"
  outputs
    . results:
    file work-dir / "results.txt"
    . error:
    file work-dir / "error.txt"
  # {
    GWL_INPUT="{{inputs:symbols}}"
    GWL_RESULTS="{{outputs:results}}"
    GWL_ERROR="{{outputs:error}}"
    GWL_SYMBOL_OF=$(cat {{inputs:of}})
    GWL_DEBUG_PATH="$_GWL_PROFILE/lib/debug"

    export GWL_INPUT
    export GWL_RESULTS
    export GWL_ERROR
    export GWL_SYMBOL_OF
    export GWL_DEBUG_PATH

    LD_PRELOAD="{{inputs:instrumenter}}" {{launch-command}}
  }

process unify-results (with pkgs)
  synopsis "Unify the results of all packages PKGS."
  packages "babeltrace" "gawk" "lttng-tools" "util-linux"
  inputs
    . trace:
    file "coverage-trace"
    . rest:
    map
      lambda (pkg)
        file pkg / "results.txt"
      . pkgs
  outputs
    . text:
    file "results.txt"
    . latex:
    file "results.tex"
    . trace:
    file "trace-results.txt"
  # {
    awk -f make-text-results.awk {{inputs::rest}} | column --table > {{outputs:text}}
    awk -f make-latex-results.awk {{outputs:text}} > {{outputs:latex}}

    lttng stop
    lttng destroy
    babeltrace2 {{inputs:trace}} | awk -f parse-trace.awk | column --table > {{outputs:trace}}
  }

define : make-instrument-processes . args
  map
    cut apply <> args
    list list-symbols instrument-package

;; This is a list of commands that is part of coreutils.  Some commands are
;; commented because they do not run correctly.  For some commands, I believe
;; that the reason is that the shell has a built-in version.  For example,
;; testing the `true' command will not actually call coreutils' version of
;; `true' but will instead use the built-in `true' of the shell.
define coreutils-commands
  map
    lambda (cmd)
      list
        . "coreutils"
        . #:work-dir : file : string-append "coreutils-" cmd
        . #:debug-file : string-append cmd ".debug"
        . #:launch-command cmd
    list
;      . "["
      . "b2sum"
      . "base32"
      . "base64"
      . "basename"
      . "basenc"
      . "cat"
      . "chcon"
      . "chgrp"
      . "chmod"
      . "chown"
      . "chroot"
      . "cksum"
      . "comm"
      . "cp"
      . "csplit"
      . "cut"
      . "date"
      . "dd"
      . "df"
      . "dir"
      . "dircolors"
      . "dirname"
      . "du"
;      . "echo"
      . "env"
      . "expand"
      . "expr"
      . "factor"
;      . "false"
      . "fmt"
      . "fold"
      . "groups"
      . "head"
      . "hostid"
      . "id"
      . "install"
      . "join"
;      . "kill"
      . "link"
      . "ln"
      . "logname"
      . "ls"
      . "md5sum"
      . "mkdir"
      . "mkfifo"
      . "mknod"
      . "mktemp"
      . "mv"
      . "nice"
      . "nl"
      . "nohup"
      . "nproc"
      . "numfmt"
      . "od"
      . "paste"
      . "pathchk"
      . "pinky"
      . "pr"
      . "printenv"
;      . "printf"
      . "ptx"
;      . "pwd"
      . "readlink"
      . "realpath"
      . "rm"
      . "rmdir"
      . "runcon"
      . "seq"
      . "sha1sum"
      . "sha224sum"
      . "sha256sum"
      . "sha384sum"
      . "sha512sum"
      . "shred"
      . "shuf"
      . "sleep"
      . "sort"
      . "split"
      . "stat"
      . "stdbuf"
      . "stty"
      . "sum"
      . "sync"
      . "tac"
      . "tail"
      . "tee"
;      . "test"
      . "timeout"
      . "touch"
      . "tr"
;      . "true"
      . "truncate"
      . "tsort"
      . "tty"
      . "uname"
      . "unexpand"
      . "uniq"
      . "unlink"
      . "uptime"
      . "users"
      . "vdir"
      . "wc"
      . "who"
      . "whoami"
      . "yes"

define : use-wf-package package . args
  append
    list
      . : string-append package "-wf"
      . #:debug-file : string-append package ".debug"
      . #:launch-command package
    . args

define other-packages
  list
    use-wf-package "blender"
    use-wf-package "bpftrace"
    ' "gcc"
    use-wf-package "curl"
    use-wf-package "dbus"
                   . #:debug-file "libdbus*.so*.debug"
                   . #:launch-command "dbus-send"
    use-wf-package "ffmpeg"
                   . #:debug-file "libavcodec.so*.debug"
    use-wf-package "git"
    use-wf-package "gstreamer"
                   . #:debug-file "libgstreamer*.so*.debug"
                   . #:launch-command "gst-launch-1.0"
    use-wf-package "httpd"
    use-wf-package "imagemagick"
                   . #:debug-file "libMagickCore*.so*.debug"
                   . #:launch-command "compare"
    use-wf-package "libpng"
                   . #:debug-file "libpng*.so*.debug"
                   . #:launch-command "pngfix"
    ' "make"
    use-wf-package "mozjs"
                   . #:debug-file "js102.debug"
                   . #:launch-command "js102"
    use-wf-package "mysql"
    use-wf-package "nginx"
    use-wf-package "opencv"
                   . #:debug-file "libopencv_core.so*.debug"
                   . #:launch-command "opencv_version"
    use-wf-package "perl"
                   . #:debug-file "libperl.so*.debug"
    use-wf-package "poco"
                   . #:debug-file "libPocoNet.so*.debug"
                   . #:launch-command "cpspc"
    use-wf-package "pulseaudio"
                   . #:debug-file "libpulse.so*.debug"
    use-wf-package "python"
                   . #:debug-file "libpython3.*.so*.debug"
                   . #:launch-command "python3"
    use-wf-package "radare2"
                   . #:debug-file "libr_core.so*.debug"
                   . #:launch-command "radare2"
    use-wf-package "sqlite"
                   . #:debug-file "sqlite3.debug"
                   . #:launch-command "sqlite3"
    use-wf-package "squid"
    use-wf-package "tcpdump"
    use-wf-package "vim"
    use-wf-package "wireshark"
    use-wf-package "xz"

define all-packages
  append
    . coreutils-commands
    . other-packages


define processes
  append
    list
      . instrumenter
      . start-tracing-session
      unify-results
        map
          lambda* (args)
            or
              and=>
                memq #:work-dir args
                . cadr
              car args
          . all-packages
    append-map
      lambda (args)
        apply make-instrument-processes args
      . all-packages

workflow coverage
  synopsis "Coverage of libpatch on various packages"
  description "Given a list of packages, compute the success rate, \
  the number of instructions and the number of functions of each \
  package's binary or library"
  before
    lambda _
      display ";; Commentary:"
      newline
      display ";;"
      newline
      pretty-print
        workflow-synopsis coverage
        . #:per-line-prefix ";; "
        . #:display? #t
      display ";;"
      newline
      pretty-print
        workflow-description coverage
        . #:per-line-prefix ";; "
        . #:display? #t
      display ";;"
      newline
      display ";; Starting:"
      newline
  after
    lambda _
      display ";; End:"
      newline
      display ";;"
      newline
      display ";; Raw results can be found in coverage/results.txt"
      newline
  processes
    auto-connect processes
