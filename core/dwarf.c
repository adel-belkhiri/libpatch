/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <string.h>
#include <limits.h>
#include <regex.h>
#include <unistd.h>

#include <elfutils/libdwfl.h>

#include "core/internal.h"
#include "utils/buf.h"
#include "utils/list.h"

#define DWLF_ERR dwfl_errmsg(0)

struct mod_sym_table {
	struct mod_sym_table  *next;
	struct cds_hlist_head *symbols;
	struct region         *holes;
	char                  *name;
};

struct mod_sym {
	struct cds_hlist_node node;
	char *sym;
	GElf_Sym gsym;
	ulong hash;
};

static Dwfl *handle;
static Dwfl_Callbacks callbacks = {
	.find_elf       = dwfl_linux_proc_find_elf,
	.find_debuginfo = dwfl_standard_find_debuginfo
};

static struct mod_sym_table *symbols_tables = NULL;
static gc_mod dwarf_gc;

static void drop_callbacks(void)
{
	for (size_t i=0; i<buf_cnt(callbacks.debuginfo_path) - 1; ++i) {
		free(callbacks.debuginfo_path[i]);
	}

	buf_del(callbacks.debuginfo_path);
}

static int cmp_region(const void *A, const void *B)
{
	const struct region *a, *b;

	a = A;
	b = B;

	if (a->begin < b->begin) {
		return -1;
	}

	if (a->begin > b->begin) {
		return 1;
	}

	return 0;
}

static struct region *uniq_regions(struct region *regions)
{
	struct region *new_regions;

	buf_new(new_regions);
	buf_push(new_regions, &regions[0]);

	for (size_t i=1; i<buf_cnt(regions); ++i) {
		if (regions[i].begin == regions[i - 1].begin) {
			if (regions[i - 1].size < regions[i].size) {
				new_regions[i - 1].size = regions[i].size;
			}
			continue;
		}
		buf_push(new_regions, &regions[i]);
	}

	buf_del(regions);

	return new_regions;
}

static struct region *trim_zeroes(struct region *regions)
{
	size_t rd, wr, len;

	len = buf_cnt(regions);

	wr = 0;
	for (rd=0; rd<len; ++rd) {
		if (regions[rd].size > 0) {
			if (rd != wr) {
				memcpy(&regions[wr], &regions[rd],
				       sizeof(struct region));
			}
			++wr;
		}
	}

	assert(wr <= rd);

	buf_truncate(regions, wr);
	buf_fit(regions);

	return regions;
}

static int make_module_symbols_table(Dwfl_Module *mod, void **userdata,
				     const char *modname, Dwarf_Addr start,
				     void *preg_raw)
{
	(void)start;

	int symbols_cnt;
	struct mod_sym_table *table;
	struct region *regions;
	Dwarf_Addr end;
	size_t size;

	if (REG_NOMATCH == regexec(preg_raw, modname, 0, NULL, 0)) {
		goto out;
	}

	symbols_cnt = dwfl_module_getsymtab(mod);

	if (symbols_cnt <= 0) {
		goto out;
	}

	dwfl_module_info(mod, NULL, NULL, &end, NULL, NULL, NULL, NULL);

	assert(end > start);

	size = end - start;

	gc_add_pool(dwarf_gc, start, size);

	table = xmalloc(sizeof(*table));

	table->name    = strdup(modname);
	table->holes   = NULL;
	table->symbols = xcalloc(hash_table_bucket_count,
				 sizeof(struct cds_hlist_head));

	table->next    = symbols_tables;
	symbols_tables = table;

	*userdata = table;

	buf_new(regions);

	for (int i=0; i<symbols_cnt; ++i) {

		struct mod_sym *msym;
		const char *sym;
		GElf_Sym gsym;
		size_t sym_index;
		struct region region;

		sym = dwfl_module_getsym(mod, i, &gsym, NULL);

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

		region.begin = gsym.st_value;
		region.size  = gsym.st_size;

		buf_push(regions, &region);

		msym = xcalloc(1, sizeof(struct mod_sym));

		{
			char *at = index(sym, '@');

			if (at) {
				msym->sym = strndup(sym, at - sym);
			} else {
				msym->sym = strdup(sym);
			}
		}

		msym->hash = elf_hash(msym->sym);
		memcpy(&msym->gsym, &gsym, sizeof(gsym));

		sym_index = msym->hash & (hash_table_bucket_count - 1);

		cds_hlist_add_head(&msym->node, &table->symbols[sym_index]);
	}

	qsort(regions, buf_cnt(regions), sizeof(struct region), cmp_region);

	regions = uniq_regions(regions);

	if (buf_cnt(regions) < 2) {
		buf_del(regions);
		regions = NULL;
	} else {

		for (size_t i=0; i<buf_cnt(regions) - 1; ++i) {

			size_t max_size;
			const u8 *bytes;
			size_t bi;

			regions[i].begin += regions[i].size;
			max_size = regions[i + 1].begin - regions[i].begin;

			bytes = cast(const u8*, regions[i].begin);
			for (bi=0; bi<max_size;) {

#define TEST_NOP_PRIMITIVE(ID, PATTERN...)				\
				({					\
					u8 ID[] = { PATTERN };		\
					size_t max_n;			\
									\
					max_n = sizeof(ID);		\
									\
					if (max_n <= max_size - bi) {	\
									\
						if (0 == memcmp(bytes + bi, ID, max_n)) { \
							bi        += max_n; \
							continue;	\
						}			\
					}				\
				})

#define TEST_NOP(PATTERN...) TEST_NOP_PRIMITIVE(MAKE_ID(nop_pattern), PATTERN)

				TEST_NOP(0x90); /* nop */
				TEST_NOP(0x66, 0x90); /* xchg %ax, %ax */
				TEST_NOP(0x0f, 0x1f, 0x00); /* nopl(%rax) */
				TEST_NOP(0x0f, 0x1f, 0x40, 0x00); /* nopl 0x0(%rax) */
				TEST_NOP(0x0f, 0x1f, 0x44, 0x00, 0x00); /* nopl 0x0(%rax, %rax, 1) */
				TEST_NOP(0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00); /* nopw (%rax, %rax, 1) */
				TEST_NOP(0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00); /* nopl 0x0(%rax) */
				TEST_NOP(0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00); /* nopl 0x0(%rax, %rax, 1) */
				TEST_NOP(0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00); /* nopw 0x0(%rax, %rax, 1q) */
				TEST_NOP(0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00); /* nopw %cs:0x0(%rax, %rax, 1) */
				TEST_NOP(0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00); /* nopw %cs:(%rax, %rax) */
#undef TEST_NOP
#undef TEST_NOP_PRIMITIVE
				break;
			}

			regions[i].size = bi;
		}
	}

	if (regions) {
		table->holes = trim_zeroes(regions);
	} else {
		table->holes = NULL;
	}
out:
	return DWARF_CB_OK;
}

static void drop_module_symbols_table(struct mod_sym_table *table)
{
	for (size_t i=0; i<hash_table_bucket_count; ++i) {
		struct mod_sym *it, *tmp;
		struct cds_hlist_head *head;

		head = &table->symbols[i];

		cds_hlist_for_each_entry_safe_2(it, tmp, head, node) {
			free(it->sym);
			xfree(it);
		}
	}

	if (table->holes) {

		struct region *hole;

		buf_for_each(hole, table->holes) {
			assert(hole->size > 0);
		}

		buf_del(table->holes);
	}

	xfree(table->symbols);
	free(table->name);
	xfree(table);
}

static char *get_exe(void)
{
	char *exe = xmalloc(PATH_MAX);
	exe = realpath("/proc/self/exe", exe);

	if (!exe) {
		panic("get_exe() - %m");
	}

	return exe;
}

static void reclaim_holes(struct mod_region *regions, size_t regions_cnt)
{
	for (size_t i=0; i<regions_cnt; ++i) {
		dwarf_release_hole(regions[i].begin, regions[i].size);
	}
}

patch_err init_dwarf(char **dpaths, const char *filter_module)
{
	pid_t pid;
	regex_t preg;
	patch_err err;

	err = PATCH_BUG;

	dwarf_gc = gc_register_module("core/dwarf", reclaim_holes);

	callbacks.debuginfo_path = dpaths;

	for (size_t i=0; i<buf_cnt(dpaths) - 1; ++i) {
		dpaths[i] = strdup(dpaths[i]);
	}

	err    = PATCH_EDWARF;
	handle = dwfl_begin(&callbacks);

	if (NULL == handle) {
		tracef("dwfl_begin(): %s", DWLF_ERR);
		goto fail_begin;
	}

	dwfl_report_begin(handle);

	pid = getpid();

	if (0 != dwfl_linux_proc_report(handle, pid)) {
		tracef("dwfl_linux_proc_report(pid=%d): %s",
			 pid, DWLF_ERR);
		goto fail_report;
	}

	(void) dwfl_report_end(handle, NULL, NULL);

	if (filter_module) {
		regcomp(&preg, filter_module, REG_EXTENDED | REG_NOSUB);
	} else {
		char *exe;
		char path[PATH_MAX];

		exe = get_exe();

		snprintf(path, sizeof(path), "^%s$", exe);

		regcomp(&preg, path, REG_NOSUB);

		xfree(exe);
	}

	dwfl_getmodules(handle, make_module_symbols_table, &preg, 0);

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
	struct mod_sym_table *table, *next;

	table = next = symbols_tables;

	while (table) {
		next = table->next;
		drop_module_symbols_table(table);
		table = next;
	}

	symbols_tables = NULL;

	dwfl_end(handle);
	drop_callbacks();

	handle = NULL;

	return PATCH_OK;
}

patch_err dwarf_addr_info(uptr addr, uptr *faddr, size_t *size,
			  const char **fsym)
{
	patch_err err;
	Dwfl_Module *mod;
	GElf_Off offset;
	GElf_Sym sym;
	const char *found;

	tracef("dwarf_addr_info(addr=%zu)", addr);

	err = PATCH_EDWARF;
	mod = dwfl_addrmodule(handle, addr);

	if (!mod) {
		tracef("Could not found module with address: %s",
			 DWLF_ERR);
		goto out;
	}

	found = dwfl_module_addrinfo(mod, addr, &offset, &sym,
				     NULL, NULL, NULL);

	if (!found) {
		tracef("Could not find symbol with address in module: %s",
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
				       const char *sym, uptr *faddr,
				       size_t *fsize)
{
	ulong hash;
	size_t index;
	struct cds_hlist_head *head;
	struct mod_sym *msym;

	assert_pow2(hash_table_bucket_count);

	hash  = elf_hash(sym);
	index = hash & (hash_table_bucket_count - 1);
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
	for (it=symbols_tables; it; it=it->next) {
		err = dwarf_sym_info_module(it, sym, faddr, fsize);
		if (PATCH_OK == err) {
			goto out;
		}
	}

	tracef("dwarf_sym_info(%s): Could not resolve symbol", sym);
out:
	return err;
}

static struct region *find_module_hole(struct mod_sym_table *mod, uptr target)
{
	size_t lo, hi;

	lo = 0;
	hi = buf_cnt(mod->holes);

	while (lo < hi) {

		size_t i;
		struct region *hole;

		i    = (lo + hi) / 2;
		hole = &mod->holes[i];

		if (target < hole->begin) {
			hi = i;
		} else if (target > hole->begin) {
			if (target < hole->begin + hole->size) {
				return hole;
			}
			lo = i + 1;
		} else {
			return hole;
		}
	}

	return NULL;
}

static patch_err dwarf_acquire_module_hole(struct mod_sym_table *mod,
					   uptr target, size_t require_size,
					   uptr *begin, size_t *size)
{
	struct region *hole;
	patch_err ret;

	ret  = PATCH_ETRAMP;
	hole = find_module_hole(mod, target);

	if (hole) {

		size_t real_size;

		real_size = hole->size - (target - hole->begin);

		assert(target >= hole->begin);

		if (real_size >= require_size) {
			*begin     = hole->begin;
			*size      = hole->size;
			hole->size = 0;
			ret        = PATCH_OK;
		}
	}

	return ret;
}

patch_err dwarf_acquire_hole(uptr target, size_t require_size,
			     uptr *begin, size_t *size)
{
	Dwfl_Module *mod;
	patch_err err;
	void **userdata;

	mod = dwfl_addrmodule(handle, target);
	err = PATCH_EDWARF;

	if (!mod) {
		tracef("Can't find module that contains address %p",
		       cast(void*, target));
		goto out;
	}

	dwfl_module_info(mod, &userdata,
			 NULL, NULL, NULL,
			 NULL, NULL, NULL);

	assert(mod == dwfl_addrmodule(handle, target + require_size));

	err = dwarf_acquire_module_hole(*userdata, target, require_size, begin, size);
out:
	return err;
}

static patch_err dwarf_release_module_hole(struct mod_sym_table *mod,
					   uptr begin, size_t size)
{
	struct region *hole;

	hole = find_module_hole(mod, begin);

	if (hole) {
		hole->size = size;
		return PATCH_OK;
	}

	tracef("Can't find matching hole [%p-%p] in module %s",
		 cast(void*, begin),
		 cast(void*, begin + size),
		 mod->name);

	return PATCH_EFAIL;
}

patch_err dwarf_release_hole(uptr begin, size_t size)
{
	Dwfl_Module *mod;
	patch_err err;
	void **userdata;

	mod = dwfl_addrmodule(handle, begin);
	err = PATCH_EDWARF;

	if (!mod) {
		tracef("Can't find module that contains address %p",
		       cast(void*, begin));
		goto out;
	}

	dwfl_module_info(mod, &userdata,
			 NULL, NULL, NULL,
			 NULL, NULL, NULL);

	err = dwarf_release_module_hole(*userdata, begin, size);
out:
	return err;
}
