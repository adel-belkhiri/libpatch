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

-include .config.mk

prefix?=$(DESTDIR)/usr/local
libdir?=$(prefix)/lib
includedir?=$(prefix)/include
datarootdir?=$(prefix)/share

-include .local.mk

ARCH?=$(shell uname --machine)
CC?=gcc
CFLAGS?=-Werror -O2 -g

ifeq ($(CC), cc)
CC=gcc
endif

SOURCES=$(wildcard core/*.c mem/*.c utils/*.c arch/$(ARCH)/*.c)
ASM_SOURCES=$(wildcard arch/$(ARCH)/*s)
OBJECTS=$(SOURCES:%.c=%.o) $(ASM_SOURCES:%.s=%.o)
DEPS=capstone liburcu-bp

# Scheme bindings
GSOURCES=$(wildcard libpatch/*.scm)
GOBJECTS=$(GSOURCES:%.scm=%.go)

# Scheme tests
GTESTS=$(wildcard tests/test-*.scm)

CPPFLAGS=-I. -Iinclude -iprefix include/libpatch -Iarch/$(ARCH) -include include/.libpatch/def.h
CFLAGS+=-Wall -Wextra -fvisibility=hidden

CPPFLAGS+=$(shell pkg-config --cflags-only-I $(DEPS))
CFLAGS+=$(shell pkg-config --cflags-only-other $(DEPS))
LDFLAGS+=$(shell pkg-config --libs-only-L $(DEPS))
LIBS=-pthread -ldl $(shell pkg-config --libs-only-l $(DEPS))

all: libpatch.so

check: all $(GOBJECTS)
	$(QUIET_TESTS) ./pre-inst-env ./tools/run-tests $(GTESTS)

print-%:
	@echo $* = $($*)

libpatch.so: $(OBJECTS)
	$(QUIET_LINK) $(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -shared -o $@ $^ $(LIBS)

%.o: %.c
	$(QUIET_CC) $(CC) $(CPPFLAGS) -MMD $(CFLAGS) -fPIC -c -o $@ $<

-include $(OBJECTS:%.o=%.d)

%.o: %.s
	$(QUIET_ASM) $(CC) -r -c -o $@ $<

%.go: %.scm
	$(QUIET_GUILD) ./pre-inst-env ./tools/compile-scheme $< $@ | awk '$$0 !~ /wrote.+/'

coverage-html: check
	$(QUIET_LCOV) lcov --no-external --capture --directory . --output coverage.info && \
	              lcov --remove coverage.info "*/core/panic.c" "*/include/.libpatch/*" "*/mem/alloc.c" \
	                   --output coverage.info && \
	              genhtml -o $@ coverage.info

cov.tgz: coverage-html
	$(QUIET_TAR) tar -zcvf $@ $^

clean:
	$(RM) -r coverage-html
	$(RM) cov.tgz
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

install-cov: cov.tgz
	$(QUIET_INSTALL)
	@install -d $(datarootdir)
	@install --mode 444 -t $(datarootdir) cov.tgz

.PHONY: all check clean install
