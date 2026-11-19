/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>

#include "arch/dwarf.h"
#include "core/dwarf.h"
#include "core/gc.h"
#include "core/wxe.h"
#include "utils/alloc.h"
#include "utils/buf.h"

static gc_mod dwarf_gc;

static void reclaim_holes(struct mod_region *regions, size_t regions_cnt)
{
	for (size_t i=0; i<regions_cnt; ++i) {
		dwarf_release_hole(regions[i].begin, regions[i].size);
	}
}

patch_status init_dwarf_arch(void)
{
	dwarf_gc = gc_register_module("dwarf", reclaim_holes);

	return PATCH_OK;
}

void make_module_arch(struct dw_module *mod)
{
	gc_add_pool(dwarf_gc,
		    mod->begin,
		    mod->end - mod->begin);
}

void drop_module_arch(struct dw_module *mod)
{
	if (mod->arch.occupied) {
		for (size_t i = 0; i < buf_cnt(mod->arch.holes); ++i) {
			xfree(mod->arch.occupied[i]);
		}
		xfree(mod->arch.occupied);
	}

	if (mod->arch.holes) {
		buf_del(mod->arch.holes);
	}
}

static struct region *find_module_hole(struct dw_module *mod, uptr target)
{
	size_t lo, hi;

	if (!mod->arch.holes) {
		return NULL;
	}

	lo = 0;
	hi = buf_cnt(mod->arch.holes);

	while (lo < hi) {

		size_t i;
		struct region *hole;

		i    = (lo + hi) / 2;
		hole = &mod->arch.holes[i];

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

static bool dwarf_acquire_module_hole(struct dw_module *mod,
				      uptr target, size_t require_size,
				      uptr *begin, size_t *size)
{
	struct region *hole = find_module_hole(mod, target);
	u8 **occupied;
	size_t offset;

	if (!hole || !require_size || require_size > region_end(hole) - target) {
		return false;
	}

	if (!mod->arch.occupied) {
		mod->arch.occupied = xcalloc(buf_cnt(mod->arch.holes), sizeof(u8 *));
	}
	occupied = &mod->arch.occupied[hole - mod->arch.holes];
	if (!*occupied) {
		*occupied = xcalloc(hole->size, sizeof(u8));
	}
	offset = target - hole->begin;
	if (memchr(*occupied + offset, 1, require_size)) {
		return false;
	}

	memset(*occupied + offset, 1, require_size);
	*begin = target;
	*size = require_size;
	mod->arch.used_stat++;
	mod->arch.used_size_stat += require_size;
	return true;
}

bool dwarf_acquire_hole(uptr target, size_t require_size,
			uptr *begin, size_t *size)
{
	struct dw_module *mod;

	if (!dwarf_module_at(target, &mod)) {
		return false;
	}

	return dwarf_acquire_module_hole(mod,
					 target,
					 require_size,
					 begin, size);
}

static void dwarf_release_module_hole(struct dw_module *mod,
				      uptr begin, size_t size)
{
	struct region *hole = find_module_hole(mod, begin);
	struct wxe_addr wxe_hole;
	u8 *occupied;

	if (!hole || !size || size > region_end(hole) - begin || !mod->arch.occupied) {
		panic("invalid NOP reservation in module %s", mod->name);
	}
	occupied = mod->arch.occupied[hole - mod->arch.holes];
	if (!occupied || memchr(occupied + (begin - hole->begin), 0, size)) {
		panic("releasing unreserved NOP bytes in module %s", mod->name);
	}

	wxe_addresses_pair(&wxe_hole, begin);
	memset(cast(void *, wxe_hole.wr), 0x90, size);
	memset(occupied + (begin - hole->begin), 0, size);
	mod->arch.used_stat--;
	mod->arch.used_size_stat -= size;
}

void dwarf_release_hole(uptr begin, size_t size)
{
	struct dw_module *mod;

	if (!dwarf_module_at(begin, &mod)) {
		panic("can't find module that contains address %p",
		      cast(void*, begin));
	}

	dwarf_release_module_hole(mod, begin, size);
}

void begin_add_module_arch(struct dw_module *mod)
{
	buf_new(mod->arch.holes);
}

void add_function_arch(struct dw_module *mod, struct dw_function *func)
{
	struct region region = {
		.begin = func->addr,
		.size  = func->size,
	};

	/*
	 * This is not a hole that is getting pushed, but a function region.
	 */
	buf_push(mod->arch.holes, &region);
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

void end_add_module_arch(struct dw_module *mod)
{
	struct region *regions = mod->arch.holes;

	/*
	 * Unique sort.
	 */
	qsort(regions,
	      buf_cnt(regions),
	      sizeof(struct region),
	      cmp_region);

	regions = uniq_regions(regions);

	/*
	 * The module has less than 2 functions so there can not be any hole.
	 */
	if (buf_cnt(regions) < 2) {
		buf_del(regions);
		mod->arch.holes = NULL;
		return;
	}

	for (size_t i=0; i<buf_cnt(regions) - 1; ++i) {

		size_t max_size;
		const u8 *bytes;
		size_t bi;

		regions[i].begin += regions[i].size;
		max_size = regions[i + 1].begin - regions[i].begin;

		bytes = cast(const u8*, regions[i].begin);
		for (bi=0; bi<max_size;) {

			/*
			 * FIXME: Lots of redundant checks are made here with
			 * common prefixes.
			 */
#define TEST_NOP_PRIMITIVE(ID, PATTERN...)				\
			({						\
				u8 ID[] = { PATTERN };			\
				size_t max_n;				\
									\
				max_n = sizeof(ID);			\
									\
				if (max_n <= max_size - bi) {		\
									\
					if (0 == memcmp(bytes + bi, ID, max_n)) { \
						bi        += max_n;	\
						continue;		\
					}				\
				}					\
			})

			/*
			 * As defined in
			 * <https://software.intel.com/en-us/download/intel-64-and-ia-32-architectures-sdm-combined-volumes-1-2a-2b-2c-2d-3a-3b-3c-3d-and-4>
			 * Table 4-12. Recommended Multi-Byte Sequence of NOP
			 * instruction.
			 *
			 * Not sure where the last two are coming from.
			 */
#define TEST_NOP(PATTERN...) TEST_NOP_PRIMITIVE(MAKE_ID(nop_pattern), PATTERN)

			/* nop */
			TEST_NOP(0x90);

			/* xchg %ax, %ax */
			TEST_NOP(0x66, 0x90);

			/* nopl(%rax) */
			TEST_NOP(0x0f, 0x1f, 0x00);

			/* nopl 0x0(%rax) */
			TEST_NOP(0x0f, 0x1f, 0x40, 0x00);

			/* nopl 0x0(%rax, %rax, 1) */
			TEST_NOP(0x0f, 0x1f, 0x44, 0x00, 0x00);

			/* nopw (%rax, %rax, 1) */
			TEST_NOP(0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00);

			/* nopl 0x0(%rax) */
			TEST_NOP(0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00);

			/* nopl 0x0(%rax, %rax, 1) */
			TEST_NOP(0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00);

			/* nopw 0x0(%rax, %rax, 1q) */
			TEST_NOP(0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00);

			/* nopw %cs:0x0(%rax, %rax, 1) */
			TEST_NOP(0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00);

			/* nopw %cs:(%rax, %rax) */
			TEST_NOP(0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00);
#undef TEST_NOP
#undef TEST_NOP_PRIMITIVE
			break;
		}

		/*
		 * Do not the block if there are valid instruction in it!
		 */
		if (bi != max_size) {
			regions[i].size = 0;
		} else {
			regions[i].size = bi;
		}

		/* Stat block. */
		{
			mod->arch.total_size_stat += bi;
		}
	}

	/* We can not form a hole with the last function. */
	(void) buf_pop(regions);

	mod->arch.holes = trim_zeroes(regions);
}

void dump_module_arch(const struct dw_module *mod, FILE *fp)
{
	fprintf(fp,
		"\t#:holes-count      %" PRIu64 "\n"
		"\t#:used-holes       %" PRIu64 "\n"
		"\t#:total-holes-size %" PRIu64 "\n"
		"\t#:used-holes-size  %" PRIu64 "\n",
		mod->arch.holes ? buf_cnt(mod->arch.holes) : 0,
		mod->arch.used_stat,
		mod->arch.total_size_stat,
		mod->arch.used_size_stat);
}
