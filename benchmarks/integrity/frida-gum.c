/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2025 Olivier Dion <odion@efficios.com>
 *
 * Frida-gum integrity benchmark - LD_PRELOAD library that instruments
 * all safe_* and func_* functions at startup.
 */

#define _GNU_SOURCE

#include <elf.h>
#include <fcntl.h>

#include <link.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <gum/gum.h>

static GumInterceptor *interceptor;
static GumInvocationListener *listener;

static void on_enter(GumInvocationContext *context, gpointer user_data)
{
	(void)context;
	(void)user_data;
}

static void on_leave(GumInvocationContext *context, gpointer user_data)
{
	(void)context;
	(void)user_data;
}

static void
instrument_from_elf(const char *path, ElfW(Addr) base)
{
	int fd;
	struct stat st;
	void *map;
	ElfW(Ehdr) *ehdr;
	ElfW(Shdr) *shdr;
	ElfW(Sym) *symtab = NULL;
	char *strtab = NULL;
	size_t symcount = 0;

	fd = open(path, O_RDONLY);
	if (fd < 0) {
		return;
	}

	if (fstat(fd, &st) < 0) {
		close(fd);
		return;
	}

	map = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);

	if (map == MAP_FAILED) {
		return;
	}

	ehdr = (ElfW(Ehdr) *)map;

	/* Validate ELF magic */
	if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) {
		goto out;
	}

	shdr = (ElfW(Shdr) *)((char *)map + ehdr->e_shoff);

	/* Find .symtab and .strtab */
	for (int i = 0; i < ehdr->e_shnum; i++) {
		if (shdr[i].sh_type == SHT_SYMTAB) {
			symtab = (ElfW(Sym) *)((char *)map + shdr[i].sh_offset);
			symcount = shdr[i].sh_size / sizeof(ElfW(Sym));
			/* strtab index is in sh_link */
			strtab = (char *)map + shdr[shdr[i].sh_link].sh_offset;
			break;
		}
	}

	if (symtab == NULL || strtab == NULL) {
		goto out;
	}

	/* Instrument safe_* functions */
	for (size_t i = 0; i < symcount; i++) {
		ElfW(Sym) *sym = &symtab[i];

		if (ELF64_ST_TYPE(sym->st_info) != STT_FUNC) {
			continue;
		}

		if (sym->st_value == 0) {
			continue;
		}

		const char *symname = &strtab[sym->st_name];

		/* Skip runtime/libc functions that we should not instrument */
		if (strcmp(symname, "_start") == 0 ||
		    strcmp(symname, "_init") == 0 ||
		    strcmp(symname, "_fini") == 0 ||
		    strncmp(symname, "__libc_", 7) == 0 ||
		    strncmp(symname, "__do_", 5) == 0 ||
		    strncmp(symname, "__cxa_", 6) == 0 ||
		    strncmp(symname, "_dl_", 4) == 0 ||
		    strcmp(symname, "deregister_tm_clones") == 0 ||
		    strcmp(symname, "register_tm_clones") == 0 ||
		    strcmp(symname, "frame_dummy") == 0 ||
		    strcmp(symname, "__frame_dummy_init_array_entry") == 0) {
			continue;
		}

		gpointer func_addr = (gpointer)(base + sym->st_value);

		gum_interceptor_attach(interceptor, func_addr, listener,
				       NULL, GUM_ATTACH_FLAGS_NONE);
	}

out:
	munmap(map, st.st_size);
}

static int
get_base_callback(struct dl_phdr_info *info, size_t size, void *data)
{
	(void)size;
	ElfW(Addr) *base = data;

	/* Main executable has empty name */
	if (info->dlpi_name == NULL || info->dlpi_name[0] == '\0') {
		*base = info->dlpi_addr;
		return 1; /* Stop iteration */
	}

	return 0;
}

__attribute__((constructor))
static void init_frida_gum(void)
{
	char exe_path[4096];
	ssize_t len;
	ElfW(Addr) base = 0;

	gum_init_embedded();

	interceptor = gum_interceptor_obtain();
	listener = gum_make_call_listener(on_enter, on_leave, NULL, NULL);

	/* Get the executable path */
	len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
	if (len < 0) {
		return;
	}
	exe_path[len] = '\0';

	/* Get base address for PIE executables */
	dl_iterate_phdr(get_base_callback, &base);

	gum_interceptor_begin_transaction(interceptor);
	instrument_from_elf(exe_path, base);
	gum_interceptor_end_transaction(interceptor);
}

__attribute__((destructor))
static void fini_frida_gum(void)
{
	gum_interceptor_detach(interceptor, listener);
	g_object_unref(listener);
	g_object_unref(interceptor);
	gum_deinit_embedded();
}
