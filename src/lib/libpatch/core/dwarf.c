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

#include <dwarf.h>
#include <elfutils/libdwfl.h>

#include "arch/dwarf.h"
#include "core/dwarf.h"
#include "core/global.h"
#include "core/last-error.h"
#include "core/wxe.h"
#include "utils/alloc.h"
#include "utils/buf.h"
#include "utils/list.h"

extern void init_dwarf_arch(void);
extern void begin_add_module_arch(struct dw_module *mod);
extern void end_add_module_arch(struct dw_module *mod);
extern void make_module_arch(struct dw_module *mod);
extern void drop_module_arch(struct dw_module *mod);
extern void add_function_arch(struct dw_module *mod, struct dw_function *func);
extern void dump_module_arch(const struct dw_module *mod, FILE *fp);

struct refresh_closure {
	bool (*procedure)(void*, Dwarf_Addr, Dwarf_Addr, const char *);
	void *data;
	struct dw_module *match;
};

static CDS_LIST_HEAD(modules);

static char *the_default_module = NULL;


Dwfl *dwfl_handle;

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

static struct dw_module *make_module(Dwfl_Module *dwfl_mod,
				     const char *name, uptr begin, uptr end)
{
	struct dw_module *mod = xmalloc(sizeof(struct dw_module) +
					sizeof(struct cds_hlist_head) *
					hash_table_bucket_count);

	mod->dwfl_mod = dwfl_mod;
	mod->name     = strdup(name);
	mod->begin    = begin;
	mod->end      = end;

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

patch_status dwarf_register_function(const char *name, uptr address, size_t size)
{
	struct dw_module *mod;
	patch_status status;

	if (!name || !*name || !address || !size || size > UINTPTR_MAX - address) {
		return push_error(PATCH_ERR_INVAL, "invalid generated function", NULL);
	}
	cds_list_for_each_entry(mod, &modules, node) {
		if (address >= mod->end || address + size <= mod->begin) {
			continue;
		}
		if (!mod->dwfl_mod && mod->begin == address &&
		    mod->end == address + size && streq(mod->name, name)) {
			return PATCH_OK;
		}
		if (!mod->dwfl_mod) {
			return push_error(PATCH_ERR_LOCATION, "generated functions overlap", NULL);
		}
		/* E9 mappings may lie within a broad ELF module address span. */
		for (size_t i = 0; i < buf_cnt(mod->functions); ++i) {
			const struct dw_function *function = mod->functions[i];
			if (address < function->addr + function->size &&
			    function->addr < address + size) {
				return push_error(PATCH_ERR_LOCATION, "generated function overlaps an ELF function", NULL);
			}
		}
	}
	/*
	 * GC attaches libdwfl to the process even when generated functions are
	 * the first registrations. Populate its ELF module table as well.
	 */
	dwfl_report_begin_add(dwfl_handle);
	int report_status = dwfl_linux_proc_report(dwfl_handle, getpid());
	int end_status = dwfl_report_end(dwfl_handle, NULL, NULL);
	if (report_status != 0 || end_status != 0) {
		return push_error(PATCH_ERR_SYS, "cannot report process modules", NULL);
	}
	status = wxe_register_range(address, address + size);
	if (PATCH_OK != status) {
		return status;
	}
	mod = make_module(NULL, name, address, address + size);
	/* One explicit function, with no inferred padding holes. */
	make_function(mod, address, size, name);
	mod->functions_stat = 1;
	return PATCH_OK;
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

	dwfl_module_info(dwfl_mod, NULL, NULL, &end,
			 NULL, NULL, NULL, NULL);

	closure      = closure_raw;
	mod_basename = basename(modname);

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

	/* Not an executable region. */
	if (PATCH_OK != wxe_scan(start, end, modname)) {
		return DWARF_CB_OK;
	}

	mod = make_module(dwfl_mod, mod_basename, start, end);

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
	pid_t pid;

	closure->match = NULL;

	dwfl_report_begin_add(dwfl_handle);

	pid = getpid();

	if (0 != dwfl_linux_proc_report(dwfl_handle, pid)) {
		goto fail_report;
	}

	(void) dwfl_report_end(dwfl_handle, NULL, NULL);

	dwfl_getmodules(dwfl_handle, refresh_module, closure, 0);

fail_report:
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

struct dw_module *dwarf_find_module(const char *module)
{
	struct dw_module *mod;

	if (!module) {
		module = the_default_module;
	}

	cds_list_for_each_entry(mod, &modules, node) {
		if (0 == fnmatch(module, mod->name, 0)) {
			return mod;
		}
	}

	return dwarf_refresh_modules_table_symbol(module);
}

patch_status init_dwarf(void)
{
	static Dwfl_Callbacks callbacks = {
		.find_elf       = dwfl_linux_proc_find_elf,
		.find_debuginfo = dwfl_standard_find_debuginfo,
	};

	patch_status ret = PATCH_BUG;

	init_dwarf_arch();

	the_default_module = xmalloc(PATH_MAX);

	if (NULL == realpath("/proc/self/exe", the_default_module)) {
		panic("could not resolve /proc/self/exe #:prefix %s - %m",
		      the_default_module);
	}

	{
		char *tmp          = the_default_module;
		the_default_module = strdup(basename(tmp));
		xfree(tmp);
	}

	callbacks.debuginfo_path = debuginfo_paths;

	dwfl_handle = dwfl_begin(&callbacks);

	if (dwfl_handle) {
		ret = PATCH_OK;
	} else {
		ret = push_error(PATCH_ERR_INIT,
				 "failed to start dwarf session",
				 NULL);
	}

	return ret;
}

void fini_dwarf(void)
{
	struct dw_module *mod, *tmp;

	cds_list_for_each_entry_safe(mod, tmp, &modules, node) {
		drop_module(mod);
	}

	free(the_default_module);

	dwfl_end(dwfl_handle);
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

bool dwarf_modules_reported(void)
{
	return !cds_list_empty(&modules);
}

void dump_dwarf(FILE *fp)
{
	const struct dw_module *mod;

	fputs("dwarf:\n", fp);

	cds_list_for_each_entry(mod, &modules, node) {
		dump_module(mod, fp);
		fputc('\n', fp);
	}
}

#define DWARF_STACK_POINTER 0x7

void dwarf_cfa_offsets(const uptr *addresses,
		       s64 *offsets,
		       bool *defined,
		       size_t count)
{
	struct dw_module *mod;
	Dwarf_CFI *cfi_debug, *cfi_eh;
	Dwarf_Addr eh_bias, debug_bias;

	for (size_t k=0; k<count; ++k) {
		defined[k] = false;
	}

	if (!dwarf_module_at(addresses[0], &mod)) {
		panic("trying to get CFA offsets of invalid address: %p",
		      addresses[0]);
	}

	if (!mod->dwfl_mod) {
		return;
	}

	cfi_eh    = dwfl_module_eh_cfi(mod->dwfl_mod, &eh_bias);
	cfi_debug = dwfl_module_dwarf_cfi(mod->dwfl_mod, &debug_bias);

	for (size_t k=0; k<count; ++k) {

		Dwarf_Addr the_offset;
		Dwarf_Addr start, end;
		Dwarf_Frame *frame;
		Dwarf_Addr bias;
		bool is_defined;
		Dwarf_Op *ops;
		size_t nops;
		uptr addr;

		addr = addresses[k];

		if (0 == dwarf_cfi_addrframe(cfi_eh, addr - eh_bias, &frame)) {
			bias = eh_bias;
		} else if (0 == dwarf_cfi_addrframe(cfi_debug, addr - debug_bias, &frame)) {
			bias = debug_bias;
		} else {
			continue;
		}

		(void) dwarf_frame_info(frame,
					&start,
					&end,
					NULL);

		if (0 != dwarf_frame_cfa(frame, &ops, &nops)) {
			continue;
		}

		is_defined = false;
		the_offset = 0;

		/* Only support single operation. */
		if (1 != nops) {
			goto too_much_operations;
		}

		/* Only support sum on register. */
		if (DW_OP_bregx != ops->atom) {
			goto operation_not_supported;
		}

		/* Only support operation on stack pointer. */
		if (DWARF_STACK_POINTER != ops->number) {
			goto operand_not_supported;
		}

		defined[k] = is_defined = true;
		offsets[k] = the_offset = ops->number2;

	too_much_operations:
	operation_not_supported:
	operand_not_supported:
		assert((start <= addr - bias) &&
		       (addr - bias < end));

		/*
		 * Reuse the same frame information for next addresses if possible.
		 */
		for (size_t j=k+1; j<count; ++j) {

			uptr next_addr = addresses[j];

			assert(next_addr > addr);

			if (next_addr - bias < end) {
				defined[j] = is_defined;
				offsets[j] = the_offset;
				continue;
			}

			k = j - 1;

			break;
		}

		free(frame);
	}
}
