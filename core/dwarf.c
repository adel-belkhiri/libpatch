/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <unistd.h>
#include <regex.h>

#include <elfutils/libdwfl.h>

#include "core/internal.h"
#include "utils/buf.h"
#include "utils/list.h"

#define DWLF_ERR dwfl_errmsg(0)

struct mod_sym_table {
	struct cds_hlist_head *symbols;
	char *name;
};

struct mod_sym {
	struct cds_hlist_node node;
	const char *sym;
	GElf_Sym gsym;
	ulong hash;
};

static Dwfl *handle;
static Dwfl_Callbacks callbacks = {
	.find_elf       = dwfl_linux_proc_find_elf,
	.find_debuginfo = dwfl_standard_find_debuginfo
};

static struct mod_sym_table *symbols_tables;
static size_t bucket_per_table;

static void drop_callbacks(void)
{
	for (size_t i=0; i<buf_cnt(callbacks.debuginfo_path) - 1; ++i) {
		free(callbacks.debuginfo_path[i]);
	}

	buf_del(callbacks.debuginfo_path);
}

static int make_module_symbols_table(Dwfl_Module *mod, void **nil,
				     const char *modname, Dwarf_Addr start,
				     void *preg_raw)
{
	(void)nil;
	(void)start;

	size_t bucket_cnt;
	int symbols_cnt;
	struct mod_sym_table *table;

	if (REG_NOMATCH == regexec(preg_raw, modname, 0, NULL, 0)) {
		goto out;
	}

	symbols_cnt = dwfl_module_getsymtab(mod);

	if (symbols_cnt <= 0) {
		goto out;
	}

	bucket_cnt = cast(size_t, bucket_per_table);

	table = buf_alloc(symbols_tables);

	table->symbols = xcalloc(bucket_cnt, sizeof(struct cds_hlist_head));
	table->name    = strdup(modname);

	for (int i=0; i<symbols_cnt; ++i) {

		struct mod_sym *msym;
		const char *sym;
		GElf_Sym gsym;
		size_t index;

		sym = dwfl_module_getsym(mod, i, &gsym, NULL);

		if (STT_FUNC != ELF64_ST_TYPE(gsym.st_info)) {
			continue;
		}

		msym = xcalloc(1, sizeof(struct mod_sym));

		msym->sym  = sym;
		msym->hash = elf_hash(sym);
		memcpy(&msym->gsym, &gsym, sizeof(gsym));

		index = msym->hash & (bucket_cnt - 1);

		cds_hlist_add_head(&msym->node, &table->symbols[index]);
	}
	fflush(NULL);

out:
	return DWARF_CB_OK;
}

static void drop_module_symbols_table(struct mod_sym_table *table)
{
	for (size_t i=0; i<bucket_per_table; ++i) {
		struct mod_sym *it, *tmp;
		struct cds_hlist_head *head;

		head = &table->symbols[i];

		cds_hlist_for_each_entry_safe_2(it, tmp, head, node) {
			xfree(it);
		}
	}

	xfree(table->symbols);
	xfree(table->name);
}

static char *get_exe(void)
{
	return realpath("/proc/self/exe", NULL);
}

patch_err init_dwarf(char **dpaths, size_t bucket_cnt, const char *filter_module)
{
	patch_err err;
	pid_t pid;
	regex_t preg;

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

	buf_new(symbols_tables);

	bucket_per_table = bucket_cnt;

	if (filter_module) {
		regcomp(&preg, filter_module, REG_EXTENDED | REG_NOSUB);
	} else {
		char *exe = get_exe();
		regcomp(&preg, exe, REG_NOSUB);
		xfree(exe);
	}

	dwfl_getmodules(handle, make_module_symbols_table,
			cast(void*, &preg), 0);

	regfree(&preg);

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
	struct mod_sym_table *table;

	buf_for_each(table, symbols_tables) {
		drop_module_symbols_table(table);
	}

	buf_del(symbols_tables);

	dwfl_end(handle);
	drop_callbacks();

	handle = NULL;

	return PATCH_OK;
}

patch_err dwarf_addr_info(uptr addr, uptr *faddr, size_t *size, const char **fsym)
{
	patch_err err;
	Dwfl_Module *mod;
	GElf_Off offset;
	GElf_Sym sym;
	const char *found;

	err_push("dwarf_addr_info(addr=%zu)", addr);

	err = PATCH_EDWARF;
	mod = dwfl_addrmodule(handle, addr);

	if (!mod) {
		err_push("Could not found module with address: %s",
			 DWLF_ERR);
		goto out;
	}

	found = dwfl_module_addrinfo(mod, addr, &offset, &sym,
				     NULL, NULL, NULL);

	if (!found) {
		err_push("Could not find symbol with address in module: %s",
			 DWLF_ERR);
		goto out;
	}

	*faddr = addr - offset;
	*size  = sym.st_size;
	*fsym  = found;
	err    = PATCH_OK;
out:
	return err;
}

static patch_err dwarf_sym_info_module(struct mod_sym_table *mod,
				       const char *sym, uptr *faddr, size_t *fsize)
{
	ulong hash;
	size_t index;
	struct cds_hlist_head *head;
	struct mod_sym *msym;

	hash  = elf_hash(sym);
	index = hash & (bucket_per_table - 1);
	head  = &mod->symbols[index];

	cds_hlist_for_each_entry_2(msym, head, node) {
		if ((hash == msym->hash) && streq(sym, msym->sym)) {
			*faddr = msym->gsym.st_value;
			*fsize = msym->gsym.st_size;
			return PATCH_OK;
		}
	}

	return PATCH_EDWARF;
}

patch_err dwarf_sym_info(const char *sym, uptr *faddr, size_t *fsize)
{
	struct mod_sym_table *it;
	patch_err err;

	err = PATCH_EDWARF;
	buf_for_each(it, symbols_tables) {
		err = dwarf_sym_info_module(it, sym, faddr, fsize);
		if (PATCH_OK == err) {
			goto out;
		}
	}

	err_push("dwarf_sym_info(%s): Could not resolve symbol", sym);
out:
	return err;
}
