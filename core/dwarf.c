/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <unistd.h>

#include <elfutils/libdwfl.h>

#include "core/internal.h"
#include "utils/buf.h"

static Dwfl *handle;
static Dwfl_Callbacks callbacks = {
		.find_elf       = dwfl_linux_proc_find_elf,
		.find_debuginfo = dwfl_standard_find_debuginfo
};

#define DWLF_ERR dwfl_errmsg(0)

static void drop_callbacks(void)
{
	for (size_t i=0; i<buf_cnt(callbacks.debuginfo_path) - 1; ++i) {
		free(callbacks.debuginfo_path[i]);
	}

	buf_del(callbacks.debuginfo_path);
}

patch_err init_dwarf(char **dpaths)
{
	patch_err err;
	pid_t pid;

	INIT_ERR(err, "init_dwarf()");

	callbacks.debuginfo_path = dpaths;

	for (size_t i=0; i<buf_cnt(dpaths) - 1; ++i) {
		dpaths[i] = strdup(dpaths[i]);
	}

	err    = PATCH_EDWARF;
	handle = dwfl_begin(&callbacks);

	if (NULL == handle) {
		err_push("dwfl_begin(): %s", DWLF_ERR);
		goto fail_begin;
	}

	dwfl_report_begin(handle);

	pid = getpid();

	if (0 != dwfl_linux_proc_report(handle, pid)) {
		err_push("dwfl_linux_proc_report(pid=%d): %s",
			 pid, DWLF_ERR);
		goto fail_report;
	}

	/* FIXME:  What does this return? */
	dwfl_report_end(handle, NULL, NULL);

	err = PATCH_OK;

	goto out;

fail_report:
	dwfl_end(handle);
fail_begin:
	drop_callbacks();
out:
	return err;
}

patch_err fini_dwarf(void)
{
	dwfl_end(handle);
	drop_callbacks();

	handle = NULL;

	return PATCH_OK;
}

struct match_info {
	union {
		uptr       addr;
		const char *sym;
	};
	uptr   faddr;
	size_t fsize;
};

static int find_addr_info(Dwfl_Module *mod, void **nil,
			  const char *modname, Dwarf_Addr start, void *arg)
{
	(void)nil;
	(void)start;
	(void)modname;

	struct match_info *match;
	GElf_Sym sym;
	GElf_Off offset;

	const char *found;

	match = arg;
	found = dwfl_module_addrinfo(mod, match->addr, &offset, &sym,
				     NULL, NULL, NULL);
	if (found) {

		/* WARNING: match->sym alias match->addr! */
		match->faddr = match->addr - offset;
		match->fsize = sym.st_size;
		match->sym   = found;

		return DWARF_CB_ABORT;
	}

	return DWARF_CB_OK;

}

patch_err dwarf_addr_info(uptr addr, uptr *faddr, size_t *size, const char **fsym)
{
	patch_err err;
	struct match_info info = {
		.addr = addr
	};

	err = PATCH_EDWARF;

	if (dwfl_getmodules(handle, find_addr_info, &info, 0) > 0) {
		err    = PATCH_OK;
		*faddr = info.faddr;
		*size  = info.fsize;
		*fsym  = info.sym;
	} else {
		err_push("dwarf_addr_info(%zu): %s", addr, DWLF_ERR);
		err_push("Could not resolve address");
		err = PATCH_EDWARF;
	}

	return err;
}

static int find_sym_info(Dwfl_Module *mod, void **nil,
			  const char *modname, Dwarf_Addr start, void *arg)
{
	(void)nil;
	(void)start;
	(void)modname;

	struct match_info *match;
	GElf_Sym sym;
	GElf_Addr addr;
	int cnt;

	match = arg;
	cnt   = dwfl_module_getsymtab(mod);

	if (cnt < 0) {
		err_push("find_sym_info(modname=%s): %s", modname);
		goto next;
	}

	for (int i=0; i<cnt; ++i) {

		const char *name;

		name = dwfl_module_getsym_info(mod, i, &sym, &addr, NULL, NULL, NULL);

		if (name && streq(match->sym, name)) {
			match->faddr = addr;
			match->fsize = sym.st_size;

			return DWARF_CB_ABORT;
		}
	}
next:
	return DWARF_CB_OK;

}

patch_err dwarf_sym_info(const char *sym, uptr *faddr, size_t *size)
{
	patch_err err;

	struct match_info info = {
		.sym = sym
	};

	if (dwfl_getmodules(handle, find_sym_info, &info, 0) > 0) {
		err    = PATCH_OK;
		*faddr = info.faddr;
		*size  = info.fsize;
	} else {
		err_push("dwarf_sym_info(%s): %s", sym, DWLF_ERR);
		err_push("Could not resolve symbol");
		err = PATCH_EDWARF;
	}

	return err;
}
