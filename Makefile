# SPDX-License-Identifier: GPL-2.0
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
QUIET_CCHECK  = @echo    '     CPPCHECK ';
QUIET_TEXI    = @echo    '     TEXI     ' $@;

GCC_WARNINGS=-Warray-bounds=2 -Wno-override-init -Wattribute-alias -Wcast-align -Wchar-subscripts -Wdouble-promotion -Wduplicated-branches -Wduplicated-cond -Wunreachable-code -Wendif-labels -Wextra -Wfloat-equal -Winit-self -Winline -Wcast-align -Wmissing-include-dirs -Wno-unused-parameter -Wnonnull -Wnonnull-compare -Wnull-dereference -Wshadow -Wsign-compare -Wstrict-overflow=5 -Wstringop-overflow=4 -Wno-stringop-truncation -Wuninitialized -Wwrite-strings

CPPCHECK_SUPPRESS=--suppressions-list=.cppcheck-suppress.txt --suppress="*:$(GUIX_ENVIRONMENT)/*"

-include .config.mk

prefix?=$(DESTDIR)/usr/local
libdir?=$(prefix)/lib
includedir?=$(prefix)/include
datarootdir?=$(prefix)/share

-include .local.mk

ARCH?=$(shell uname --machine)
CC?=gcc
CFLAGS?=-Werror -O2 -g

SOURCES=$(wildcard core/*.c mem/*.c utils/*.c arch/$(ARCH)/*.c)
ASM_SOURCES=$(wildcard arch/$(ARCH)/*s)
OBJECTS=$(SOURCES:%.c=%.o) $(ASM_SOURCES:%.s=%.o)
DEPS=capstone liburcu-bp

# Test library
TSOURCES=$(wildcard tests/libtest/*.S tests/libtest/$(ARCH)/*.S)
TOBJECTS=$(TSOURCES:%.S=%.o)

# Scheme bindings
GSOURCES=$(wildcard libpatch/*.scm)
GOBJECTS=$(GSOURCES:%.scm=%.go)

# Scheme tests
SIMPLE_GTESTS=$(wildcard tests/test-*.scm)
STRESS_GTESTS=$(wildcard tests/stress/test-*.scm)

CPPFLAGS=-I. -Iinclude -iprefix include/libpatch -Iarch/$(ARCH) -include include/.libpatch/def.h
CFLAGS+=-Wall -Wextra $(GCC_WARNINGS) -fvisibility=hidden

CPPFLAGS+=$(shell pkg-config --cflags-only-I $(DEPS))
CFLAGS+=$(shell pkg-config --cflags-only-other $(DEPS))
LDFLAGS+=$(shell pkg-config --libs-only-L $(DEPS))
LIBS=-pthread -ldl $(shell pkg-config --libs-only-l $(DEPS))

ifeq ($(CC), cc)
CC=gcc
else ifeq ($(CC), clang)
CFLAGS += -Wno-unknown-warning-option
endif


all: libpatch.so

static-check:
	$(QUIET_CCHECK) cppcheck --enable=all $(CPPCHECK_SUPPRESS) --quiet --force $(CPPFLAGS) -I $(GUIX_ENVIRONMENT)/include .

check: all $(GOBJECTS) tests/libtest.so
	$(QUIET_TESTS) ./pre-inst-env ./tools/run-tests $(SIMPLE_GTESTS)

check-stress: all $(GOBJECTS) tests/libtest.so
	$(QUIET_TESTS) ./pre-inst-env ./tools/run-tests $(STRESS_GTESTS)

print-%:
	@echo $* = $($*)

libpatch.so: $(OBJECTS)
	$(QUIET_LINK) $(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -shared -o $@ $^ $(LIBS)

tests/libtest.so: $(TOBJECTS)
	$(QUIET_LINK) $(CC) -shared -o $@ $^

%.o: %.c
	$(QUIET_CC) $(CC) $(CPPFLAGS) -MMD $(CFLAGS) -fPIC -c -o $@ $<

-include $(OBJECTS:%.o=%.d)

%.o: %.s
	$(QUIET_ASM) $(CC) -c -o $@ $<

tests/%.o: tests/%.S
	$(QUIET_ASM) $(CC) -I arch/$(ARCH) -c -o $@ $<

%.go: %.scm
	$(QUIET_GUILD) ./pre-inst-env ./tools/compile-scheme $< $@ | awk '$$0 !~ /wrote.+/'

LCOV=lcov --rc lcov_branch_coverage=1

coverage.info: check
	$(QUIET_LCOV) $(LCOV) --no-external --capture --directory . --output $@ && \
	              $(LCOV) --remove $@ "*/core/panic.c" "*/include/.libpatch/*" "*/mem/alloc.c" \
	                      --output $@

coverage-extended: check-stress coverage-summary.txt

coverage-html: coverage.info
	@genhtml --branch-coverage -o $@ $^

coverage-summary.txt: coverage.info
	$(QUIET_LCOV) $(LCOV) --summary $^ | awk 'NR > 2'> $@

clean:
	$(RM) -r coverage-html
	$(RM) coverage-summary.txt
	$(RM) -r doc/libpatch.html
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

install: all
	$(QUIET_INSTALL)
	@install -d $(libdir)
	@install -t $(libdir) libpatch.so
	@install -d $(includedir)/libpatch
	@install --mode 444 -t $(includedir)/libpatch include/libpatch/patch.h
	@install -d $(includedir)/libpatch/x86_64
	@install --mode 444 -t $(includedir)/libpatch/x86_64 include/libpatch/x86_64/patch.h
	@install -d $(libdir)/pkgconfig
	@install --mode 644 -t $(libdir)/pkgconfig etc/libpatch.pc

install-cov: coverage-summary.txt
	$(QUIET_INSTALL)
	@install -d $(datarootdir)
	@install --mode 444 -t $(datarootdir) $^

info: doc/libpatch.info
pdf:  doc/libpatch.pdf
html: doc/libpatch.html

%.pdf: %.texi
	$(QUIET_TEXI) texi2pdf --build=clean $< --output $@

%.info: %.texi
	$(QUIET_TEXI) texi2any --info $< --output $@

%.html: %.texi
	$(QUIET_TEXI) texi2any --html $< --output $@

.PHONY: all check check-stress clean html info install install-cov pdf
