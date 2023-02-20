# SPDX-License-Identifier: GPL-3.0-or-later
#
# Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>

QUIET_CC      = @echo    '     CC       ' $@;
QUIET_ASM     = @echo    '     ASM      ' $@;
QUIET_LINK    = @echo    '     LINK     ' $@;
QUIET_GUILD   = @echo    '     GUILD    ' $@;
QUIET_TESTS   = @echo    '     TESTS    ';
QUIET_LCOV    = @echo    '     LCOV     ';
QUIET_INSTALL = @echo    '     INSTALL  ';
QUIET_TAR     = @echo    '     TAR      ' $@;
QUIET_TEXI    = @echo    '     TEXI     ' $@;

include .config.mk

prefix?=$(DESTDIR)/usr/local
libdir?=$(prefix)/lib
includedir?=$(prefix)/include
datarootdir?=$(prefix)/share

guilegodir?=$(libdir)/guile/3.0/site-ccache/libpatch
guileextdir?=$(libdir)/guile/3.0/extensions
guilescmdir?=$(datarootdir)/guile/site/3.0/libpatch

-include .local.mk

CFLAGS?=-Werror -O2 -g
DEFS?=

SOURCES=$(wildcard core/*.c mem/*.c sys/*.c utils/*.c arch/$(arch)/*.c)
ASM_SOURCES=$(wildcard arch/$(arch)/*.S)
OBJECTS=$(SOURCES:%.c=%.o) $(ASM_SOURCES:%.S=%.o)
DEPS=capstone libdw libunwind-ptrace liburcu-bp

# Test library
TSOURCES=$(wildcard tests/libtest/*.S tests/libtest/$(arch)/*.S)
TOBJECTS=$(TSOURCES:%.S=%.o)

# Scheme bindings
GSOURCES=$(wildcard libpatch/*.scm)
GOBJECTS=$(GSOURCES:%.scm=%.go)

# Scheme tests
SIMPLE_GTESTS=$(wildcard tests/test-*.scm)
STRESS_GTESTS=$(wildcard tests/stress/test-*.scm)

# Example tests
EXAMPLES=$(patsubst %.c,%,$(wildcard examples/*.c))

# Native tests
NATIVES=$(patsubst %.c,%,$(wildcard tests/natives/*.c))

# Tools
TOOLS=tools/benchmark tools/throughput-benchmark tools/libpatch-memory-usage

# RPATH
RPATH:=-Wl,-rpath=$(libdir)

ifdef ENABLE_DYNINST_BENCHMARK
TOOLS+=tools/dyninst tools/benchmark-nopatch tools/throughput-benchmark-nopatch tools/nolibpatch-memory-usage tools/dyninst-memory-usage
endif

# Optional
ifdef ENABLE_TRACEPOINTS
DEPS += lttng-ust
endif

ifdef ENABLE_COVERAGE
CFLAGS+=-fprofile-arch -ftest-coverage
endif

# Flags
BASE_CPPFLAGS= $(DEFS) -I. -Iinclude -iprefix include/libpatch -include include/.libpatch/def.h
BASE_CFLAGS=-Wall -Wextra -fvisibility=hidden -Wno-unused-function $(CFLAGS)

ifeq ($(CC), gcc)
BASE_CFLAGS += -Warray-bounds=2 -Wno-override-init -Wattribute-alias -Wcast-align -Wchar-subscripts -Wdouble-promotion -Wduplicated-branches -Wduplicated-cond -Wunreachable-code -Wendif-labels -Wextra -Wfloat-equal -Winit-self -Winline -Wcast-align -Wmissing-include-dirs -Wno-unused-parameter -Wnonnull -Wnonnull-compare -Wnull-dereference -Wshadow -Wsign-compare -Wstrict-overflow=5 -Wstringop-overflow=4 -Wno-stringop-truncation -Wuninitialized -Wwrite-strings
else ifeq ($(CC), clang)
BASE_CFLAGS += -Wno-unknown-warning-option -Wno-cast-align -Wno-unused-parameter
endif

CPPFLAGS:=$(BASE_CPPFLAGS) -Iarch/$(arch) $(shell pkg-config --cflags-only-I $(DEPS))
CFLAGS:=$(BASE_CFLAGS) $(shell pkg-config --cflags-only-other $(DEPS))
LDFLAGS+=$(shell pkg-config --libs-only-L $(DEPS))
LIBS=-pthread $(shell pkg-config --libs-only-l $(DEPS))

LIB_SOURCES=

ifdef ENABLE_LIBFTRACE
LIB_SOURCES+=lib/libftrace.c
endif

ifdef ENABLE_LIBCOVERAGE
LIB_SOURCES+=lib/libpatch-coverage.c
endif

all: libpatch.so $(LIB_SOURCES:%.c=%.so)  $(TOOLS) $(GOBJECTS) $(DOCUMENTATION)

check: all tests/libtest.so $(EXAMPLES) $(NATIVES)
	$(QUIET_TESTS) ./pre-inst-env ./tools/run-tests $(SIMPLE_GTESTS)

check-nocolor: all tests/libtest.so $(EXAMPLES) $(NATIVES)
	$(QUIET_TESTS) NOCOLOR=1 ./pre-inst-env ./tools/run-tests $(SIMPLE_GTESTS)

check-fuzz: all tests/libtest.so $(EXAMPLES) $(NATIVES)
	$(QUIET_TESTS) ./pre-inst-env ./tools/run-fuzz-tests $(SIMPLE_GTESTS)

print-%:
	@echo $* = $($*)

tools/libpatch-memory-usage: tools/memory-usage.c tools/dummy.h libpatch.so
	$(QUIET_LINK) $(CC) -O2 -I include -L . $(RPATH) -o $@ $< -lpatch

tools/nolibpatch-memory-usage: tools/memory-usage.c tools/dummy.h
	$(QUIET_LINK) $(CC) -O2 -I include -L . $(RPATH) -D WITHOUT_PATCH -o $@ $<

tools/throughput-benchmark: tools/throughput-benchmark.c tools/dummy.h
	$(QUIET_LINK) $(CC) -O2 -I include -D WITH_LIBPATCH -L . $(RPATH) -o $@ $< -pthread -lrt -lpatch

tools/throughput-benchmark-nopatch: tools/throughput-benchmark.c tools/dummy.h
	$(QUIET_LINK) $(CC) -O2 -I include -L . $(RPATH) -o $@ $< -pthread -lrt

tools/benchmark: tools/benchmark.c libpatch.so
	$(QUIET_LINK) $(CC) -O2 -ggdb3 -I include -L . $(RPATH) -o $@ $< -pthread -lpatch -linproctrace -ldl

# Because Dyninst segault otherwise...
tools/benchmark-nopatch: tools/benchmark.c tools/dummy.h
	$(QUIET_LINK) $(CC) -O2 -I include -DWITHOUT_PATCH -L . $(RPATH) -o $@ $< -pthread -ldl

# Dyninst has no pkg-config file ...
tools/dyninst: tools/dyninst.cpp
	$(QUIET_LINK) $(CXX) -O2 -I include -I $(GUIX_ENVIRONMENT)/include -L $(GUIX_ENVIRONMENT)/lib -o $@ $^ -pthread -ldyninstAPI

tools/dyninst-memory-usage: tools/dyninst-memory-usage.cpp
	$(QUIET_LINK) $(CXX) -O2 -I include -I $(GUIX_ENVIRONMENT)/include -L $(GUIX_ENVIRONMENT)/lib -o $@ $^ -ldyninstAPI

tools/dummy.h:
	@for i in $$(seq 0 32767); do echo "__attribute__((optimize(\"O0\"))) static void dummy_$$i(void) { asm volatile(\"call main\"); }" >> $@; done

LIBS_CPPFLAGS=$(BASE_CPPFLAGS) $(shell pkg-config --cflags-only-I lttng-ust)
LIBS_CFLAGS=$(BASE_CFLAGS) $(shell pkg-config --cflags-only-other lttng-ust)
LIBS_LDFLAGS=$(BASE_LDFLAGS) $(shell pkg-config --libs-only-L lttng-ust)
LIBS_LIBS=$(BASE_LDFLAGS) $(shell pkg-config --libs-only-l lttng-ust)

lib/lib%.so: lib/lib%.c libpatch.so
	$(QUIET_LINK) $(CC) $(LIBS_CPPFLAGS) $(LIBS_CFLAGS) $(LIBS_LDFLAGS) -L . $(RPATH) -shared -fPIC -o $@ $^ $(LIBS_LIBS) -ldl

libpatch.so: $(OBJECTS)
	$(QUIET_LINK) $(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -shared -o $@ $^ $(LIBS)

tests/libtest.so: $(TOBJECTS)
	$(QUIET_LINK) $(CC) -shared -o $@ $^

%.o: %.c
	$(QUIET_CC) $(CC) $(CPPFLAGS) -MMD $(CFLAGS) -fPIC -c -o $@ $<

-include $(OBJECTS:%.o=%.d)

%.o: %.S
	$(QUIET_ASM) $(CC) -c -o $@ $<

tests/%.o: tests/%.S
	$(QUIET_ASM) $(CC) -I arch/$(arch) -c -o $@ $<

%.go: %.scm libpatch.so
	$(QUIET_GUILD) ./pre-inst-env ./tools/compile-scheme $< $@ | awk '$$0 !~ /wrote.+/'

examples/%: examples/%.c libpatch.so
	$(QUIET_CC) $(CC) -O0 -falign-functions -falign-jumps -falign-labels -falign-loops -g -I include/ -L. $(RPATH) -o $@ $< -lpatch

tests/natives/%: tests/natives/%.c libpatch.so
	$(QUIET_CC) $(CC) -O0 -falign-functions -falign-jumps -falign-labels -falign-loops -foptimize-sibling-calls -g  -L. -I include/ $(RPATH) -o $@ $< -lpatch -pthread

LCOV=lcov --rc lcov_branch_coverage=1

coverage.info:
	$(QUIET_LCOV) $(LCOV) --no-external --capture --directory . --output $@ && \
	              $(LCOV) --remove $@ "*/core/panic.c" "*/include/.libpatch/*" "*/mem/alloc.c" \
	                      --output $@

coverage-html: coverage.info
	@genhtml --branch-coverage -o $@ $^

coverage-summary.txt: coverage.info
	$(QUIET_LCOV) $(LCOV) --summary $^ | awk 'NR > 2'> $@

clean:
	$(RM) -r coverage-html
	$(RM) coverage-summary.txt
	$(RM) -r doc/libpatch.html
	find examples -type f -not -iname "*.c" -and -not -name ".gitignore" -delete
	find . -iname "*.aux" -delete
	find . -iname "*.cp" -delete
	find . -iname "*.cps" -delete
	find . -iname "*.log" -delete
	find . -iname "*.toc" -delete
	find . -iname "*.pdf" -delete
	find . -iname "*.info" -delete
	find . -iname "*.gcno" -delete
	find . -iname "*.gcda" -delete
	find . -iname "*.log" -delete
	find . -iname "*.trs" -delete
	find . -iname "*.go" -delete
	find . -iname "*.o" -delete
	find . -iname "*.d" -delete
	find . -iname "*.so" -delete
	find . -iname "*.out" -delete
	find . -iname "*.tar.gz" -delete

install-libpatch:
	@install -d $(libdir)
	@install -t $(libdir) libpatch.so
	@install -t $(libdir) $(wildcard lib/*.so) || true
	@install -d $(bindir)
	@install -t $(bindir) scripts/ftrace scripts/patch-coverage $(INSTALL_TOOLS)
	@install -d $(includedir)/libpatch
	@install --mode 444 -t $(includedir)/libpatch include/libpatch/patch.h
	@install -d $(includedir)/libpatch/x86_64
	@install --mode 444 -t $(includedir)/libpatch/x86_64 include/libpatch/x86_64/patch.h
	@install -d $(libdir)/pkgconfig
	@install --mode 644 -t $(libdir)/pkgconfig etc/libpatch.pc

install-guile-libpatch:
	@install -d $(guileextdir)
	@install -t $(guileextdir) libpatch.so
	@install -d $(guilegodir)
	@install --mode 444 -t $(guilegodir) libpatch/*.go
	@install -d $(guilescmdir)
	@install --mode 444 -t $(guilescmdir) libpatch/*.scm

install: install-libpatch install-guile-libpatch
	$(QUIET_INSTALL)

install-cov: coverage-summary.txt
	$(QUIET_INSTALL)
	@install -d $(datarootdir)
	@install --mode 444 -t $(datarootdir) $^

info: doc/libpatch.info
pdf:  doc/libpatch.pdf
html: doc/libpatch.html

%.pdf: %.texi $(wildcard doc/*.texi)
	$(QUIET_TEXI) texi2pdf --build=clean --output $@ $<

%.info: %.texi $(wildcard doc/*.texi)
	$(QUIET_TEXI) texi2any --info --output $@ $<

%.html: %.texi $(wildcard doc/*.texi)
	texi2any --html --output $@ --css-ref=https://dthompson.us/css/dthompson.css --css-include=doc/manual.css $<

libpatch.tar.gz:
	@echo "$@"
	@git archive --format=tar.gz --prefix=libpatch/ --output $@ HEAD

guix-build: libpatch.tar.gz
	@guix time-machine --channels=.channels.scm -- \
	build --keep-failed --rounds=2 --with-source=libpatch-latest=$^ libpatch-latest

.PHONY: all check check-nocolor check-fuzz clean html info install install-cov guix-build libpatch.tar.gz pdf
