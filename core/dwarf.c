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

struct refresh_closure {
	bool (*procedure)(void*, Dwarf_Addr, Dwarf_Addr, const char *);
	void *data;
	struct dw_module *match;
};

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

	mod->name  = strdup(name);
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

static int refresh_module(Dwfl_Module *dwfl_mod, void **userdata,
			  const char *modname, Dwarf_Addr start,
			  void *closure_raw)
{
	struct refresh_closure *closure;
	const char *mod_basename;
	struct dw_module *mod;
	size_t symbols_cnt;
	Dwarf_Addr end;
	int symtab_cnt;

	(void) userdata;

	closure      = closure_raw;
	mod_basename = basename(modname);

	dwfl_module_info(dwfl_mod, NULL, NULL, &end,
			 NULL, NULL, NULL, NULL);

	/* Module does not match refresh request. */
	if (!closure->procedure(closure->data, start, end, mod_basename)) {
		return DWARF_CB_OK;
	}

	/*
	 * Module already registered!
	 * This is possible because of glob pattern.
	 */
	if (dwarf_module_at(start, &mod) || dwarf_module_at(end - 1, &mod)) {
		return DWARF_CB_OK;
	}

	mod = make_module(mod_basename, start, end);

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
	closure->match = mod;

	return DWARF_CB_ABORT;
}

static struct dw_module *dwarf_refresh_modules_table(struct refresh_closure *closure)
{
	Dwfl_Callbacks callbacks = {
		.find_elf       = dwfl_linux_proc_find_elf,
		.find_debuginfo = dwfl_standard_find_debuginfo,
		.debuginfo_path = debuginfo_paths,
	};
	Dwfl *handle;
	pid_t pid;

	closure->match = NULL;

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

	dwfl_getmodules(handle, refresh_module, closure, 0);

fail_report:
	dwfl_end(handle);
out:
	return closure->match;
}

static bool refresh_address_in_module(void *raw_addr,
				      Dwarf_Addr start, Dwarf_Addr end,
				      const char *modname)
{
	(void) modname;

	uptr addr = cast(uptr, raw_addr);

	return (start <= addr) && (addr < end);
}

static bool refresh_glob_match_module(void *raw_pattern,
				      Dwarf_Addr start, Dwarf_Addr end,
				      const char *modname)
{
	(void) start;
	(void) end;

	const char *pattern = cast(const char *, raw_pattern);

	return 0 == fnmatch(pattern, modname, 0);
}


static struct dw_module *dwarf_refresh_modules_table_address(uptr addr)
{
	struct refresh_closure closure = {
		.procedure = refresh_address_in_module,
		.data      = cast(void*, addr),
	};

	return dwarf_refresh_modules_table(&closure);
}

static struct dw_module *dwarf_refresh_modules_table_symbol(const char *pattern)
{
	struct refresh_closure closure = {
		.procedure = refresh_glob_match_module,
		.data      = cast(void*, pattern),
	};

	return dwarf_refresh_modules_table(&closure);
}

bool dwarf_resolve(uptr addr,
		   uptr *func_addr, size_t *func_size,
		   char **func_mod, char **func_sym)
{
	struct dw_module *mod;

	if (try_dwarf_resolve(addr, func_addr, func_size,
			      func_mod, func_sym)) {
		return true;
	}

	mod = dwarf_refresh_modules_table_address(addr);

	if (mod) {
		assert(address_in_module(addr, mod));
		return dwarf_resolve_in_module(mod, addr,
					       func_addr, func_size,
					       func_mod, func_sym);
	}

	return false;
}

bool dwarf_resolve_symbol(const char *module, const char *symbol,
			  uptr *func_addr, size_t *func_size)
{
	struct dw_module *mod;

	if (NULL == module) {
		module = the_default_module;
	}

	if (try_dwarf_resolve_symbol(module, symbol, func_addr, func_size)) {
		return true;
	}

	mod = dwarf_refresh_modules_table_symbol(module);

	if (mod) {
		assert(0 == fnmatch(module, mod->name, 0));
		return dwarf_resolve_symbol_in_module(mod, symbol,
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

static void do_dwarf_module_iterate(struct dw_module *mod,
				    void *state,
				    void (*module_info)(void *, const char*,
							uptr, uptr),
				    enum patch_iterate
				    (*iterator)(void *,
						const char *,
						uintptr_t,
						uintptr_t))
{
	struct dw_function **it;

	module_info(state, mod->name, mod->begin, mod->end);

	buf_for_each(it, mod->functions) {
		switch (iterator(state,
				 (*it)->sym,
				 (*it)->addr,
				 (*it)->size)) {
		case PATCH_ITERATE_CONTINUE:
			break;
		case PATCH_ITERATE_STOP:
			return;
		default:
			panic("invalid iterator state");
		}
	}
}

static bool try_dwarf_module_iterate(const char *module,
				     void *state,
				     void (*module_info)(void *, const char*,
							 uptr, uptr),
				     enum patch_iterate
				     (*iterator)(void *,
						 const char *,
						 uintptr_t,
						 uintptr_t))
{
	struct dw_module *mod;

	cds_list_for_each_entry(mod, &modules, node) {
		if (0 == fnmatch(module, mod->name, 0)) {
			do_dwarf_module_iterate(mod, state, module_info, iterator);
			return true;
		}
	}

	return false;
}

bool dwarf_module_iterate(const char *module,
			  void *state,
			  void (*module_info)(void *, const char*,
					      uptr, uptr),
			  enum patch_iterate
			  (*iterator)(void *,
				      const char *,
				      uintptr_t,
				      uintptr_t))
{
	struct dw_module *mod;

	if (NULL == module) {
		module = the_default_module;
	}

	if (try_dwarf_module_iterate(module, state, module_info, iterator)) {
		return true;
	}

	mod = dwarf_refresh_modules_table_symbol(module);

	if (mod) {
		do_dwarf_module_iterate(mod, state, module_info, iterator);
		return true;
	}

	return false;
}
