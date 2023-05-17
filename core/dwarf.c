/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <fnmatch.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <elfutils/libdwfl.h>

#include "arch/dwarf.h"
#include "core/dwarf.h"
#include "core/global.h"
#include "mem/alloc.h"
#include "utils/buf.h"
#include "utils/list.h"

extern void init_dwarf_arch(void);
extern void begin_add_module_arch(struct dw_module *mod);
extern void end_add_module_arch(struct dw_module *mod);
extern void make_module_arch(struct dw_module *mod);
extern void drop_module_arch(struct dw_module *mod);
extern void add_function_arch(struct dw_module *mod, struct dw_function *func);
extern void dump_module_arch(const struct dw_module *mod, FILE *fp);

static CDS_LIST_HEAD(modules);

static char *the_default_module = NULL;

static struct dw_function *make_function(struct dw_module *mod,
					 uptr addr, size_t size, const char *sym)
{
	size_t reverse_k;
	u64 hash;
	struct dw_function *func = xmalloc(sizeof(struct dw_function));

	func->addr = addr;
	func->size = size;
	func->sym  = strdup(sym);

	hash      = elf_hash(sym);
	reverse_k = hash & (hash_table_bucket_count - 1);


	cds_hlist_init(&func->reverse_hnode);
	cds_hlist_add_head(&func->reverse_hnode,
			   &mod->reverse_buckets[reverse_k]);

	buf_push(mod->functions, &func);

	return func;
}

static void drop_function(struct dw_function *func)
{
	cds_hlist_del(&func->reverse_hnode);
	free(func->sym);
	xfree(func);
}

static struct dw_module *make_module(const char *name, uptr begin, uptr end)
{
	struct dw_module *mod = xmalloc(sizeof(struct dw_module) +
					sizeof(struct cds_hlist_head) *
					hash_table_bucket_count);

	mod->name  = strdup(basename(name));
	mod->begin = begin;
	mod->end   = end;

	CDS_INIT_LIST_HEAD(&mod->node);

	for (size_t k=0; k<hash_table_bucket_count; ++k) {
		CDS_INIT_HLIST_HEAD(&mod->reverse_buckets[k]);
	}

	buf_new(mod->functions);

	cds_list_add(&mod->node, &modules);

	make_module_arch(mod);

	return mod;
}

static void drop_module(struct dw_module *mod)
{
	struct dw_function **it;

	drop_module_arch(mod);

	buf_for_each(it, mod->functions) {
		drop_function(*it);
	}
	buf_del(mod->functions);

	xfree(mod->name);

	cds_list_del(&mod->node);

	xfree(mod);
}

static bool address_in_function(uptr addr, const struct dw_function *func)
{
	return ((func->addr <= addr) &&
		(addr < (func->addr + func->size)));
}

static bool address_in_module(uptr addr, const struct dw_module *mod)
{
	return (mod->begin <= addr) && (addr < mod->end);
}

static bool dwarf_resolve_symbol_in_module(struct dw_module *mod, const char *symbol,
					   uptr *func_addr, size_t *func_size)
{
	struct cds_hlist_head *head;
	struct dw_function *func;
	size_t k;
	u64 hash;

	assert_pow2(hash_table_bucket_count);

	hash  = elf_hash(symbol);
	k     = hash & (hash_table_bucket_count - 1);
	head  = &mod->reverse_buckets[k];

	cds_hlist_for_each_entry_2(func, head, reverse_hnode) {
		if (streq(symbol, func->sym)) {
			*func_addr = func->addr;
			*func_size = func->size;
			return true;
		}
	}

	return false;
}

static bool dwarf_resolve_in_module(struct dw_module *mod, uptr addr,
				    uptr *func_addr, size_t *func_size,
				    char **func_mod, char **func_sym)
{
	struct dw_function *func;
	size_t lo, hi;

	lo = 0;
	hi = buf_cnt(mod->functions);

	while (lo < hi) {

		size_t i;

		i    = (lo + hi) / 2;
		func = mod->functions[i];

		if (addr < func->addr) {
			hi = i;
		} else if (addr > func->addr) {
			if (addr < func->addr + func->size) {
				goto found;
			}
			lo = i + 1;
		} else {
			goto found;
		}
	}

	return false;
found:
	*func_addr = func->addr;
	*func_size = func->size;
	*func_mod  = mod->name;
	*func_sym  = func->sym;

	return true;
}

static bool try_dwarf_resolve(uptr addr,
			      uptr *func_addr, size_t *func_size,
			      char **func_mod, char **func_sym)
{
	struct dw_module *mod;

	cds_list_for_each_entry(mod, &modules, node) {
		if (address_in_module(addr, mod)) {
			return dwarf_resolve_in_module(mod, addr,
						       func_addr, func_size,
						       func_mod, func_sym);
		}
	}

	return false;
}

static bool try_dwarf_resolve_symbol(const char *module, const char *symbol,
				     uptr *func_addr, size_t *func_size)
{
	struct dw_module *mod;

	cds_list_for_each_entry(mod, &modules, node) {
		if (0 == fnmatch(module, mod->name, 0)) {
			return dwarf_resolve_symbol_in_module(mod, symbol,
							      func_addr, func_size);
		}
	}

	return false;
}

static void add_function(struct dw_module *mod, const char *func_sym,
			 uptr func_addr, size_t func_size)
{
	struct dw_function *func;

	func = make_function(mod, func_addr, func_size, func_sym);

	add_function_arch(mod, func);
}

bool dwarf_module_at(uptr at, struct dw_module **pmod)
{
	struct dw_module *mod;

	cds_list_for_each_entry(mod, &modules, node) {
		if (address_in_module(at, mod)) {
			*pmod = mod;
			return true;
		}
	}

	return false;
}

static int cmp_function(const void *A, const void *B)
{
	const struct dw_function *a, *b;

	a = *cast(struct dw_function **, A);
	b = *cast(struct dw_function **, B);

	if (a->addr < b->addr) {
		return -1;
	}

	if (a->addr > b->addr) {
		return 1;
	}

	return 0;
}

static int add_module(Dwfl_Module *dwfl_mod, void **userdata,
		      const char *modname, Dwarf_Addr start,
		      void *count_raw)
{
	Dwarf_Addr end;
	struct dw_module *mod;
	size_t symbols_cnt;
	int symtab_cnt;
	size_t *count = count_raw;

	dwfl_module_info(dwfl_mod, NULL, NULL, &end,
			 NULL, NULL, NULL, NULL);

	if (dwarf_module_at(start, &mod) || dwarf_module_at(end - 1, &mod)) {
		goto out;
	}

	mod = make_module(modname, start, end);

	*count += 1;

	symtab_cnt = dwfl_module_getsymtab(dwfl_mod);

	if (symtab_cnt <= 0) {
		goto out;
	}

	symbols_cnt = cast(size_t, symtab_cnt);

	begin_add_module_arch(mod);
	for (size_t k=0; k<symbols_cnt; ++k) {

		const char *sym;
		GElf_Sym gsym;

		sym = dwfl_module_getsym(dwfl_mod, k, &gsym, NULL);

		switch (ELF64_ST_TYPE(gsym.st_info)) {
		case STT_FUNC:
		case STT_GNU_IFUNC:
			break;
		default:
			continue;
		}

		if (!gsym.st_value || !gsym.st_size) {
			continue;
		}

		add_function(mod, sym, gsym.st_value, gsym.st_size);
	}
	end_add_module_arch(mod);

	qsort(mod->functions,
	      buf_cnt(mod->functions),
	      sizeof(struct dw_function *),
	      cmp_function);
out:
	return DWARF_CB_OK;
}

size_t dwarf_refresh_modules_table(void)
{
	Dwfl_Callbacks callbacks = {
		.find_elf       = dwfl_linux_proc_find_elf,
		.find_debuginfo = dwfl_standard_find_debuginfo,
		.debuginfo_path = debuginfo_paths,
	};
	Dwfl *handle;
	pid_t pid;
	size_t count;

	count  = 0;
	handle = dwfl_begin(&callbacks);

	if (NULL == handle) {
		goto out;
	}

	dwfl_report_begin(handle);

	pid = getpid();

	if (0 != dwfl_linux_proc_report(handle, pid)) {
		goto fail_report;
	}

	(void) dwfl_report_end(handle, NULL, NULL);

	count = 0;

	dwfl_getmodules(handle, add_module, &count, 0);

fail_report:
	dwfl_end(handle);
out:
	return count;
}

bool dwarf_resolve(uptr addr,
		   uptr *func_addr, size_t *func_size,
		   char **func_mod, char **func_sym)
{
	if (try_dwarf_resolve(addr, func_addr, func_size,
			      func_mod, func_sym)) {
		return true;
	}

	if (dwarf_refresh_modules_table() > 0) {
		return try_dwarf_resolve(addr, func_addr, func_size,
					 func_mod, func_sym);
	}

	return false;
}

bool dwarf_resolve_symbol(const char *module, const char *symbol,
			  uptr *func_addr, size_t *func_size)
{
	if (NULL == module) {
		module = the_default_module;
	}

	if (try_dwarf_resolve_symbol(module, symbol, func_addr, func_size)) {
		return true;
	}

	if (dwarf_refresh_modules_table() > 0) {
		return try_dwarf_resolve_symbol(module, symbol,
						func_addr, func_size);
	}

	return false;
}

patch_status init_dwarf(void)
{
	init_dwarf_arch();

	the_default_module = xmalloc(PATH_MAX);

	if (NULL == realpath("/proc/self/exe", the_default_module)) {
		panic("could not resolve /proc/self/exe - %m");
	}

	{
		char *tmp          = the_default_module;
		the_default_module = strdup(basename(tmp));
		xfree(tmp);
	}

	dwarf_refresh_modules_table();

	return PATCH_OK;
}

void fini_dwarf(void)
{
	struct dw_module *mod, *tmp;

	cds_list_for_each_entry_safe(mod, tmp, &modules, node) {
		drop_module(mod);
	}

	free(the_default_module);
}

static void dump_module(const struct dw_module *mod, FILE *fp)
{
	fprintf(fp,
		"\t#:name             %s\n"
		"\t#:range            %p-%p\n"
		"\t#:functions        %zu\n",
		mod->name,
		cast(void*, mod->begin), cast(void*, mod->end),
		mod->functions_stat);
	dump_module_arch(mod, fp);
}

void dump_dwarf(FILE *fp)
{
	const struct dw_module *mod;

	fputs("core/dwarf:\n", fp);

	cds_list_for_each_entry(mod, &modules, node) {
		dump_module(mod, fp);
		fputc('\n', fp);
	}
}
