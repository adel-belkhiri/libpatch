/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <inttypes.h>
#include <stdio.h>
#include <sys/mman.h>
#include <limits.h>
#include <stdlib.h>

#include <libpatch/patch.h>

#include "arch/const.h"
#include "core/const.h"
#include "core/gc.h"
#include "core/global.h"
#include "core/page-allocator.h"
#include "core/trampoline.h"
#include "core/wxe.h"
#include "utils/alloc.h"

#define TRAMPOLINE_SIZE  (instruction_cache_line_size)
#define TRAMPOLINE_ALIGN (instruction_cache_line_size)

/*
 * I'm fixing a limit on the size of the pool because on some
 * distribution, binaries are compiled with `-fPIE -pie`.  Thus the
 * executable will be loaded very high in memory and we will end up with
 * a very large pool size.
 *
 * 0x400000 - 0x10000 is the "classic" case on binaries without PIE.
 */
#define MAX_POOL_SIZE 0x3f0000

struct pool {
	bool guard_page;
	struct pool *next;
	const char  *name;
	void        *write;
	void        *exec;
	u64          size;
	u64          bitmap[];
};

struct pool *pools = NULL;

static gc_mod trampoline_gc;

cattr_pure
static inline size_t bitmap_cnt(const struct pool *pool)
{
	return pool->size / system_page_size;
}

static void add_pool(const char *name, size_t size,
		     void *wr, void *ex,
		     bool guard_page)
{
	struct pool *pool;
	u64 page_cnt;

	assert((size % system_page_size) == 0);
	assert((size % TRAMPOLINE_SIZE) == 0);

	page_cnt = size / system_page_size;

	pool = xmalloc(sizeof(struct pool) +
		       page_cnt * sizeof(pool->bitmap[0]));

	pool->name = name;
	pool->size = size;

	if (wr) {
		pool->write = wr;
		pool->exec  = ex;
	} else {
		uint flags;
		char map_name[128];

		if (enable_wxe) {
			flags = ALLOC_PAGE_WXORX;
		} else {
			flags = 0;
		}

		snprintf(map_name, sizeof(map_name), "%s-trampoline", name);

		pool->write = alloc_page(map_name,
					 flags,
					 page_cnt,
					 0,
					 &pool->exec);
	}

	pool->guard_page = guard_page;

	memset(pool->bitmap, 0xff, page_cnt * sizeof(pool->bitmap[0]));

	pool->next = pools;
	pools      = pool;

	wxe_report(pool->exec, pool->write, pool->size);

	gc_add_pool(trampoline_gc, cast(uptr, pool->exec), pool->size);
}

static void add_after_null_pool(void)
{
	FILE *fmaps, *fmin_addr;
	ssize_t nread;
	void *prev_end, *begin, *end;
	u64 pool_size;
	void *pool_write, *pool_exec;
	uint flags;
	char this_exec[PATH_MAX];
	char *line;
	size_t n;
	uptr min_addr;

	if (NULL == realpath("/proc/self/exe", this_exec)) {
		goto out;
	}

	fmaps = fopen("/proc/self/maps", "r");

	if (NULL == fmaps) {
		goto out;
	}

	fmin_addr = fopen("/proc/sys/vm/mmap_min_addr", "r");

	if (NULL == fmin_addr) {
		goto failed_min_addr;
	}

	static_assert(sizeof(long unsigned) == sizeof(min_addr),
		      "Invalid sizeof min_addr");

	nread = fscanf(fmin_addr, "%lu", cast(long unsigned*, &min_addr));

	if (1 != nread) {
		goto bad_min_addr;
	}

	begin = NULL;
	end   = cast(void*, min_addr);

	line = NULL;
	n    = 0;
	while (0 < getline(&line, &n, fmaps)) {

		int rd;
		char path[PATH_MAX];

		prev_end = end;

		rd = sscanf(line, "%p-%p %*c%*c%*c%*c %*x %*x:%*x %*u %s\n",
			    &begin, &end, path);

		if (rd != 3) {
			continue;
		}

		if (!streq(path, this_exec)) {
			continue;
		}

		end   = begin;
		begin = prev_end;

		break;
	}

	free(line);

	pool_size = end - begin;

	if (pool_size > MAX_POOL_SIZE) {
		pool_size = MAX_POOL_SIZE;
		begin     = end - pool_size;
	}

	assert(0 == (pool_size & (system_page_size - 1)));

	flags = ALLOC_PAGE_FIXED;

	if (enable_wxe) {
		flags |= ALLOC_PAGE_WXORX;
	}

	pool_write = alloc_page("null-trampoline",
				flags,
				pool_size / system_page_size,
				cast(uptr, begin),
				&pool_exec);

	if (MAP_FAILED != pool_write) {
		add_pool("null", pool_size, pool_write, pool_exec, false);
	}

bad_min_addr:
	fclose(fmin_addr);
failed_min_addr:
	fclose(fmaps);
out:
	{ }
}

static void add_lib_pool(void)
{
	add_pool("lib", MAX_POOL_SIZE, NULL, NULL, false);
}

static void drop_pool(struct pool *pool)
{
	size_t size;

	for (size_t i=0; i<bitmap_cnt(pool); ++i) {
		assert(0xffffffffffffffff == pool->bitmap[i]);
	}

	size = pool->size;

	if (pool->guard_page) {
		size += system_page_size;
	}

	munmap(pool->exec, size);

	if (pool->exec != pool->write) {
		munmap(pool->write, size);
	}

	xfree(pool);
}

static void add_stack_pool(void)
{
	FILE *fmaps;
	size_t n;
	char *line;
	void *end;
	void *pool_write, *pool_exec;

	fmaps = fopen("/proc/self/maps", "r");

	if (!fmaps) {
		return;
	}

	end  = NULL;
	line = NULL;
	n    = 0;

	while (getline(&line, &n, fmaps) > 0) {

		void *tmp_end;
		char *path;
		int rd;

		path = NULL;

	        rd = sscanf(line, "%*p-%p %*c%*c%*c%*c %*x %*x:%*x %*u %ms\n",
			    &tmp_end, &path);

		if ((rd == 2) && streq(path, "[stack]")) {

			uint flags;
			u64 pool_size;

			if (!end) {
				goto no_end;
			}

			pool_size = MAX_POOL_SIZE;
			flags     = ALLOC_PAGE_FIXED;

			if (enable_wxe) {
				flags |= ALLOC_PAGE_WXORX;
			}

			/*
			 * Map 1 more page for guard page.
			 */
			pool_write = alloc_page("stack-trampoline",
						flags,
						(pool_size / system_page_size) + 1,
						cast(uptr, end),
						&pool_exec);

			if (MAP_FAILED != pool_write) {
				add_pool("stack",
					 pool_size, pool_write, pool_exec,
					 true);
				/* Guard page! */
				mprotect(pool_exec + pool_size,
					 system_page_size,
					 PROT_NONE);
			}
		no_end:
			xfree(path);
			break;
		}

		if (path) {
			xfree(path);
		}

		end = tmp_end;
	}

	if (line) {
		xfree(line);
	}

	fclose(fmaps);
}

static void reclaim_trampolines(struct mod_region *regions, size_t regions_cnt)
{
	for (size_t i=0; i<regions_cnt; ++i) {
		release_trampoline(cast(void*, regions[i].begin));
	}
}

static void dump_pool(const struct pool *pool, FILE *fp)
{
	size_t i, k, cnt, cnt_rest;

	if (!pool) {
		return;
	}

	fprintf(fp,
		"\t#:name\t     %s\n"
		"\t#:executable %p-%p\n"
		"\t#:writable   %p-%p\n"
		"\t#:bitmap\n",
		pool->name,
		pool->exec, pool->exec + pool->size,
		pool->write, pool->write + pool->size);

	cnt      = bitmap_cnt(pool) / 4;
	cnt_rest = bitmap_cnt(pool) % 4;

	k = 0;
	for (i=0; i<cnt; ++i) {
		fprintf(fp,
			"\t\t%" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 "\n",
			pool->bitmap[k],
			pool->bitmap[k + 1],
			pool->bitmap[k + 2],
			pool->bitmap[k + 3]);
		k += 4;
	}

	if (cnt_rest) {
		fputc('\t', fp);
		fputc('\t', fp);
		fprintf(fp, "%" PRIx64, pool->bitmap[k++]);
		for (size_t i=1; i<cnt_rest; ++i) {
			fprintf(fp, " %" PRIx64, pool->bitmap[k++]);
		}
		fputc('\n', fp);
	}

	fputc('\n', fp);

	dump_pool(pool->next, fp);
}

void dump_trampoline(FILE *fp)
{
	fputs("trampoline:\n", fp);
	dump_pool(pools, fp);
}

static void compile_byte_pattern(u64 *masks, const struct byte_pattern *pat)
{
	if (PATTERN_ANY == pat->type) {
		for (size_t k=0; k<4; ++k) {
			masks[k] = 0xffffffffffffffff;
		}
		return;
	}

	for (size_t k=0; k<4; ++k) {
		masks[k] = 0;
	}

	for (size_t k=0; k<pat->bytes_cnt; ++k) {

		u8 byte = pat->any_of[k];
		size_t mask_index = byte / 64;
		size_t mask_shift = byte % 64;
		u64 mask = (1ULL << mask_shift);

		masks[mask_index] |= mask;
	}
}

static void compile_pattern(const struct jmp_pattern *pat, struct cjmp_pattern *cpat)
{
	for (size_t k=0; k<ARCH_JMP_PATTERN_BYTE_CNT; ++k) {
		compile_byte_pattern(cpat->masks[k], &pat->bytes[k]);
	}
}

patch_status init_trampoline(void)
{
	trampoline_gc = gc_register_module("trampoline",
					   reclaim_trampolines);
	add_after_null_pool();
	add_lib_pool();
	add_stack_pool();

	return PATCH_OK;
}

void fini_trampoline(void)
{
	for (struct pool *pool=pools; pool;) {
		struct pool *next = pool->next;
		drop_pool(pool);
		pool = next;
	}

	pools = NULL;
}

static bool match_byte(const u64 mask[4], s8 byte)
{
	union {
		u8 u;
		s8 s;
	} b = {
		.s = byte,
	};
	size_t mask_index = b.u / 64;
	size_t mask_shift = b.u % 64;

	return mask[mask_index] & (1ULL << mask_shift);
}

static bool match_bloom(u64 bloom, s8 byte)
{
	union {
		u8 u;
		s8 s;
	} b = {
		.s = byte,
	};
	size_t mask_shift = b.u % 64;

	return bloom & (1ULL << mask_shift);
}

static bool match(const struct cjmp_pattern *cpat,
		  s32 offset)
{
	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {

		s8 offset_byte;
		offset_byte = offset & 0xff;

		if (!match_byte(cpat->masks[i], offset_byte)) {
			return false;
		}

		offset >>= 8;
	}

	return true;
}

/* TODO: Assuming cache is 64. */
static bool match_uptocache(const u64 masks[ARCH_JMP_PATTERN_BYTE_CNT][4],
			    s32 offset)
{
	{
		u8 hi_bits = (offset & 0xc0);
		size_t mask_index = hi_bits / 64;
		size_t mask_shift = hi_bits % 64;
		u16 mask = (masks[0][mask_index] >> mask_shift) & 0xff;

		if (0 == mask) {
			return false;
		}
	}

	offset >>= 8;
	for (size_t i=1; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {

		s8 offset_byte;
		offset_byte = offset & 0xff;

		if (!match_byte(masks[i], offset_byte)) {
			return false;
		}

		offset >>= 8;
	}

	return true;
}

static bool match_uptopage(const u64 masks[ARCH_JMP_PATTERN_BYTE_CNT][4],
			   u64 bloom,
			   s32 offset)
{
	{
		s32 x = offset >> 16;
		for (size_t i=2; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i, x >>= 8) {

			if (!match_bloom(bloom, x & 0xff)) {
				return false;
			}

		}
	}

	{
		u8 hi_nibble = (offset >> 12) & 0xf;
		size_t mask_index = (hi_nibble << 4) / 64;
		size_t mask_shift = (hi_nibble << 4) % 64;
		u16 mask = (masks[1][mask_index] >> mask_shift) & 0xffff;

		if (0 == mask) {
			return false;
		}
	}

	offset >>= 16;
	for (size_t i=2; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i, offset >>= 8) {
		if (!match_byte(masks[i], offset & 0xff)) {
			return false;
		}
	}

	return true;
}

static bool prune_hi_byte(struct pool *pool, void *base,
			  struct cjmp_pattern *cpat)
{
	ptrdiff_t min_offset, max_offset;
	u8 min_byte, max_byte;

	min_offset = pool->exec - base;

	/* Last page is used to encode handlers address. */
	max_offset = min_offset + pool->size - system_page_size;

	if (max_offset < ARCH_MAX_NEG_JMP_REL ||
	    min_offset > ARCH_MAX_POS_JMP_REL) {
		return false;
	}

	if (min_offset < ARCH_MAX_NEG_JMP_REL) {
		min_offset = ARCH_MAX_NEG_JMP_REL;
	}

	if (max_offset > ARCH_MAX_POS_JMP_REL) {
		max_offset = ARCH_MAX_POS_JMP_REL;
	}

	min_byte = cast(s32, min_offset) >> 24;
	max_byte = cast(s32, max_offset) >> 24;

	assert(min_byte == max_byte);

	u64 and_masks[4] = { 0 };

	for (size_t k = min_byte; k <= max_byte; ++k) {
		size_t mask_index = k / 64;
		size_t mask_shift = k % 64;
		and_masks[mask_index] |= (1ULL << mask_shift);
	}

	u64 match_count = 0;
	for (size_t k = 0; k < 4; ++k) {
		u64 new_mask = cpat->masks[3][k] & and_masks[k];
		match_count += new_mask != 0;
		cpat->masks[3][k] = new_mask;
	}

	return match_count != 0;
}

struct page_iterator {
	const u64 *masks;
	u64 bloom;
	ptrdiff_t offset;
	size_t k;
	size_t max_k;
	struct pool *pool;
};

static void init_page_iterator(struct pool *pool, void *base,
			       const struct cjmp_pattern *pat,
			       struct page_iterator *it)
{
	it->pool = pool;
	it->masks = cast(const u64 *, pat->masks);
	it->offset = pool->exec - base;
	it->k = 0;
	it->max_k = bitmap_cnt(pool);
	it->bloom = 0;

	for (size_t k=0; k<ARCH_JMP_PATTERN_BYTE_CNT; ++k) {
		for (size_t i = 0; i<4; ++i) {
			it->bloom |= pat->masks[k][i];
		}
	}
}

static bool it_next_page(struct page_iterator *it,
			 size_t *page)
{
	ptrdiff_t offset = it->offset;
	u64 bloom = it->bloom;

	for (size_t i = it->k; i < it->max_k; ++i) {
		if (match_uptopage(cast(void *, it->masks), bloom, offset)) {
			it->k = i + 1;
			*page = i;
			it->offset = offset + system_page_size;
			return true;
		}

		offset += system_page_size;
	}

	it->k = it->max_k;

	return false;
}

static bool acquire_pool_trampoline(size_t padding,
				    struct pool *pool, u64 page_mask,
				    void *base,
				    struct cjmp_pattern *cpat,
				    uptr *wr, uptr *ex)
{
	struct page_iterator page_it;
	size_t page;
	bool ret;

	ret = false;

	if (!prune_hi_byte(pool, base, cpat)) {
		goto out;
	}

	init_page_iterator(pool, base, cpat, &page_it);

	while (it_next_page(&page_it, &page)) {

		u64 bits;
		void *target;
		ptrdiff_t offset;
		int rest;
		size_t i;

		i    = page;
		bits = pool->bitmap[i] & page_mask;
		rest = 0;

		if (0 == bits) {
			continue;
		}

		for (int k=__builtin_ffsll(cast(long long, bits)); k != 0;
		     k=__builtin_ffsll(cast(long long, bits))) {

			target = pool->exec + (i * system_page_size) + 64ul * (k + rest - 1ul);
			offset = target - base;

			assert(offset >= ARCH_MAX_NEG_JMP_REL);
			assert(offset <= ARCH_MAX_POS_JMP_REL);

			if (!match_uptocache(cpat->masks, offset)) {
				goto next;
			}

			for (size_t pad=0; pad<=padding; ++pad) {

				if (match(cpat, offset + pad)) {

					u64 mask;

					mask = ~(1ul << (k + rest - 1ul));
					assert(k + rest - 1ul ==
					       ((target - (pool->exec + i * system_page_size))) / 64ul);
					assert(pool->bitmap[i] != (pool->bitmap[i] & mask));
					pool->bitmap[i] &= mask;

					*ex = cast(uptr, target + pad);
					*wr = cast(uptr, pool->write + (target + pad - pool->exec));

					ret = true;

					goto found_tramp;
				}
			}
		next:
			rest += k;
			/*
			 * Double shift because k can be 64.  It's undefined behavior to
			 * shift 64 bits on a u64.  On my system it gets modulo so it's
			 * the same as shifting by 0.  This break the desired logic.
			 * Since we know that k can't be 0, we shift by k - 1 at first
			 * then by 1.
			 */
			bits = (bits >> (k - 1)) >> 1;
		}
	}
found_tramp:
out:
	return ret;
}

static bool acquire_pool_any_trampoline(size_t padding,
					struct pool *pool,
					void *base,
					uptr *wr, uptr *ex)
{
	ptrdiff_t min_dist;
	ptrdiff_t max_dist;

	min_dist = pool->exec - base;
	max_dist = min_dist + pool->size;

	if ((min_dist > ARCH_MAX_POS_JMP_REL) ||
	    (max_dist < ARCH_MAX_NEG_JMP_REL)) {
		return false;
	}

	for (size_t i=0; i<bitmap_cnt(pool); ++i) {

		void *page = pool->exec + i * system_page_size;
		ptrdiff_t dist = page - base;
		u64 bits;
		u64 mask;
		int k;
		void *target;

		if ((dist < ARCH_MAX_NEG_JMP_REL) ||
		    (dist > ARCH_MAX_POS_JMP_REL)) {
			continue;
		}

		bits = pool->bitmap[i];
		k    = __builtin_ffsll(cast(long long, bits));

		if (0 == k) {
			continue;
		}

		target = pool->exec + (i * system_page_size) + 64ul * (k - 1ul);

		mask = ~(1ul << (k + - 1ul));
		assert(k + - 1ul ==
		       ((target - (pool->exec + i * system_page_size))) / 64ul);
		assert(pool->bitmap[i] != (pool->bitmap[i] & mask));
		pool->bitmap[i] &= mask;

		*ex = cast(uptr, target);
		*wr = cast(uptr, pool->write + (target - pool->exec));

		return true;
	}

	return false;
}

/*
 * We calcule all the possibility of alignment within a page and store this as a
 * mask.  We then simply have to use that mask to check for free slots in a
 * page.
 */
static u64 compute_page_mask(size_t padding,
			     uptr base,
			     const struct jmp_pattern *pat)
{
	/*
	 * Assuming page of 4096.
	 *
	 * TODO: Refactor to make it generic.
	 */
	u64 mask, submask;
	bool carry;

	carry   = false;
	mask    = 0;
	submask = 0;

	if (PATTERN_FIX == pat->bytes[0].type) {

		u8 *plo;
		size_t lo_cnt;

		plo    = pat->bytes[0].any_of;
		lo_cnt = pat->bytes[0].bytes_cnt;

		for (size_t i=0; i<lo_cnt; ++i) {

			u8 low_byte;
			bool maybe_carry;

			maybe_carry = __builtin_add_overflow(base & 0xff,
							     plo[i],
							     &low_byte);

			if ((low_byte % 64) <= padding) {
				carry   |= maybe_carry;
				submask |= (1UL << (low_byte / 64));
			}
		}
	} else {
		carry   = true;
		submask = 0xf;
	}

	if (PATTERN_FIX == pat->bytes[1].type) {

		u8 *phi;
		size_t hi_cnt;

		phi    = pat->bytes[1].any_of;
		hi_cnt = pat->bytes[1].bytes_cnt;

		for (size_t i=0; i<hi_cnt; ++i) {

			u8 hi_nibble;

			hi_nibble = ((base + (phi[i] << 8)) >> 8) & 0xf;
			mask     |= submask << (4 * hi_nibble);

			if (carry) {
				hi_nibble = ((base + ((phi[i] + 1) << 8)) >> 8) & 0xf;
				mask     |= submask << (4 * hi_nibble);
			}
		}
	} else {
		for (size_t i=0; i<16; ++i) {
			mask |= submask << (4 * i);
		}
	}

	return mask;
}

bool acquire_trampoline(size_t padding,
			void *base, const struct jmp_pattern *pat,
			uptr *wr, uptr *ex)
{
	u64 page_mask;

	page_mask = compute_page_mask(padding, cast(uptr, base), pat);

	if (0 == page_mask) {
		goto out;
	}

	for (struct pool *pool=pools; pool; pool=pool->next) {

		bool ret;
		struct cjmp_pattern cpat;

		compile_pattern(pat, &cpat);

		ret = acquire_pool_trampoline(padding,
					      pool, page_mask,
					      base,
					      &cpat,
					      wr ,ex);
		if (ret) {
			return true;
		}
	}
out:
	return false;
}

bool acquire_any_trampoline(size_t padding, void *base, uptr *wr, uptr *ex)
{
	for (struct pool *pool=pools; pool; pool=pool->next) {

		bool ret;

		ret = acquire_pool_any_trampoline(padding,
						  pool,
						  base,
						  wr, ex);
		if (ret) {
			return true;
		}
	}

	return false;
}

static bool release_pool_trampoline(struct pool *pool, void *at_ex)
{
	ptrdiff_t dist;
	ptrdiff_t rest;
	u64 mask;
	size_t i;
	int k;

	dist = at_ex - pool->exec;

	if (dist < 0 || cast(u64, dist) >= pool->size) {
		return false;
	}

	i    = dist / system_page_size;
	rest = dist - i * system_page_size;
	k    = rest / 64ul;

	mask = (1ul << k);
	assert(pool->bitmap[i] != (pool->bitmap[i] | mask));
	pool->bitmap[i] |=mask;

	return true;
}

void release_trampoline(void *at_ex)
{
	for (struct pool *pool=pools; pool; pool=pool->next) {
		if (release_pool_trampoline(pool, at_ex)) {
			return;
		}
	}

	panic("trying to release trampoline from unknown pool %p", at_ex);
}
