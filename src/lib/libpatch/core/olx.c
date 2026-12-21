/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * olx - OLX buffers allocator.
 *
 * This allocator is similar to the trampoline allocator, but we can do
 * allocation on multiple contiguous chunks.  It's hardware independant in the
 * sens that it does use the system constants `system_page_size' and
 * `instruction_cache_line_size' but the usage of all the magical constants is
 * actually dues to the representation of the bitmap by an array of `u64'.
 *
 * We have a linked list of pools.  Each pool has a range of pages divided in
 * chunks of the size of the first level instruction cache line.  In other
 * words, each pool has `system_page_size / instruction_cache_line_size' chunks
 * which are encoded in a bitmap.  A chunk is free to be used for an allocation
 * when its bit in the bitmap is set to 1.
 *
 * When allocating and OLX buffer, the requested size is padded so that the
 * allocation fit correctly in either a single or up to 64 chunks.  To find a
 * free emplacement, the set of pools is iterated over until a free emplacement
 * is found in one of them.  If none of the pools have enough place, a new pool
 * is created.  The number of pages of a new pool is 1 plus the number of pages
 * of the previously allocated pool or zero if NULL.
 *
 * Searching a free emplacement in a pool is done by doing some bits wizardly
 * manipulation which is better explained by reading the code.  Same for
 * reclamation of the emplacement.
 *
 * NOTE: That since the OLX is part of the patch flow, the reclamation of an
 * emplacement is actually delayed until the garbage collector let's do it.
 */

#include <inttypes.h>
#include <stdio.h>
#include <sys/mman.h>

#include <pthread.h>

#include <olx/olx.h>

#include "core/const.h"
#include "core/gc.h"
#include "core/global.h"
#include "core/olx.h"
#include "core/page-allocator.h"
#include "utils/alloc.h"

#define FULL_BITMAP 0xFFFFFFFFFFFFFFFF

static gc_mod olx_gc;

struct pool {
	struct pool *next;
	void        *pages_write;
	void        *pages_exec;
	size_t       pages_cnt;
	size_t       bitmap_cnt;
	u64          bitmap[];
};

static struct pool *all_pools = NULL;

static struct pool *make_pool(struct pool *next)
{
	struct pool *pool;
	size_t pages_cnt;
	size_t bitmap_cnt;
	size_t flags;

	if (next) {
		pages_cnt = next->pages_cnt + 1;
	} else {
		pages_cnt = 1;
	}

	bitmap_cnt = pages_cnt * instruction_cache_line_per_page / 64;

	assert(bitmap_cnt > 0);

	pool = xmalloc(sizeof(struct pool) +
		       bitmap_cnt * sizeof(u64));

	pool->next       = next;
	pool->pages_cnt  = pages_cnt;
	pool->bitmap_cnt = bitmap_cnt;

	memset(pool->bitmap, 0xff, pages_cnt * sizeof(pool->bitmap[0]));

	if (enable_wxe) {
		flags = ALLOC_PAGE_WXORX;
	} else {
		flags = 0;
	}

	pool->pages_write = alloc_page("olx-buffers",
				       flags,
				       pages_cnt,
				       0,
				       &pool->pages_exec);

	gc_add_pool(olx_gc, cast(uptr, pool->pages_exec),
		    pages_cnt * system_page_size);

	return pool;
}

static void drop_pool(struct pool **ppool)
{
	struct pool *pool;
	size_t total_size;

	pool = *ppool;

	for (size_t i=0; i<pool->pages_cnt; ++i) {
		assert(FULL_BITMAP == pool->bitmap[i]);
	}
	*ppool = pool->next;

	total_size = pool->pages_cnt * system_page_size;

	munmap(pool->pages_exec, total_size);

	if (pool->pages_exec != pool->pages_write) {
		munmap(pool->pages_write, total_size);
	}

	xfree(pool);
}

static bool address_owned_by_pool(void *addr, const struct pool *pool)
{
	return ((pool->pages_exec <= addr) &&
		(addr < (pool->pages_exec + pool->pages_cnt * system_page_size)));
}

static u64 compute_size_mask(size_t size)
{
	u64 mask;

	assert((size % instruction_cache_line_size) == 0);

	mask = 0;

	for (size_t i=0; i<size / instruction_cache_line_size; ++i) {
		mask <<= 1;
		mask |= 0b1;
	}

	return mask;
}

static void *alloc_olx(struct pool *pool, size_t size, uptr *exec)
{
	u64 mask;
	size_t k, index, shift, shift_by;

	mask     = compute_size_mask(size);
	shift_by = size / instruction_cache_line_size;

	for (index=0; index<pool->bitmap_cnt; ++index) {

		u64 bitmap;

		bitmap = pool->bitmap[index];
		shift  = 0;

		while (bitmap) {
			if (mask == (bitmap & mask)) {
				goto found;
			}
			shift += shift_by;
			bitmap >>= shift_by;
		}
	}

	return NULL;
found:
	assert((pool->bitmap[index]) !=
	       (pool->bitmap[index] & ~(mask << shift)));

	pool->bitmap[index] &= ~(mask << shift);

	k = 64 * index + shift;

	*exec = cast(uptr, pool->pages_exec) + k * instruction_cache_line_size;
	return pool->pages_write + k * instruction_cache_line_size;
}

static void free_olx(struct pool *pool, void *olx, size_t size)
{
	u64 mask;
	size_t k, index, shift;
	ptrdiff_t dist;

	mask = compute_size_mask(size);

	dist = olx - pool->pages_exec;

	k     = dist / instruction_cache_line_size;
	index = k / 64;
	shift =	k % 64;

	mask <<= shift;

	assert((pool->bitmap[index]) !=
	       (pool->bitmap[index] | mask));

	pool->bitmap[index] |= mask;
}

void drop_olx_buffer(void *olx, size_t size)
{
	for (struct pool *pool=all_pools; pool; pool=pool->next) {
		if (address_owned_by_pool(olx, pool)) {
			free_olx(pool, olx, size);
			return;
		}
	}

	panic("OLX [%p:%zu] is not owned by any pool",
	      olx, size);
}

static void reclaim_olxs(struct mod_region *regions, size_t regions_cnt)
{
	for (size_t i=0; i<regions_cnt; ++i) {
		drop_olx_buffer(cast(void*, regions[i].begin),
				regions[i].size);
	}
}

patch_status init_olx(void)
{
	if (OLX_OK != olx_init(NULL, 0)) {
		return PATCH_ERR_INIT;
	}

	olx_gc = gc_register_module("olx", reclaim_olxs);

	return PATCH_OK;
}

void fini_olx(void)
{
	struct pool **pools;

	pools = &all_pools;
	while (*pools) {
		drop_pool(pools);
	}

	olx_fini();
}

/* olx_flush writes to the returned buffer. Report its executable address separately. */
void *make_olx_buffer(size_t *psize, size_t alignment, void *state)
{
	uptr *exec = state;
	size_t size;
	void *olx;
	struct pool *new_pool;

	size = *psize;

	size += pow2_padding(size, instruction_cache_line_size);

	PRE_CONDITION((size / instruction_cache_line_size) <= 64);

	for (struct pool *pool=all_pools; pool; pool=pool->next) {
		olx = alloc_olx(pool, size, exec);
		if (olx) {
			goto found;
		}
	}

	new_pool  = make_pool(all_pools);
	all_pools = new_pool;

	olx = alloc_olx(new_pool, size, exec);

	assert(olx);

	assert(0 == cast(uptr, olx) % alignment);
found:
	*psize = size;

	return olx;
}

static void dont_need_pages(void *pages, size_t pages_cnt)
{
	madvise(pages,
		pages_cnt * system_page_size,
		MADV_DONTNEED);
}

void diet_olx(void)
{
	struct pool *pool;

	for (pool=all_pools; pool; pool=pool->next) {

		bool used;

		used = false;
		for (size_t k=0; k<pool->bitmap_cnt; ++k) {
			if (FULL_BITMAP != pool->bitmap[k]) {
				used = true;
				break;
			}
		}

		if (!used) {
			dont_need_pages(pool->pages_write,
					pool->pages_cnt);
			if (pool->pages_exec != pool->pages_write) {
				dont_need_pages(pool->pages_exec,
						pool->pages_cnt);
			}
		}
	}
}

static void dump_pool(struct pool *pool, FILE *fp)
{
	size_t i, k, cnt, cnt_rest;

	if (!pool) {
		return;
	}

	fprintf(fp,
		"\t#:executable %p-%p\n"
		"\t#:writable   %p-%p\n"
		"\t#:bitmap\n",
		pool->pages_exec,
		pool->pages_exec + pool->pages_cnt * system_page_size,
		pool->pages_write,
		pool->pages_write + pool->pages_cnt * system_page_size);


	cnt      = pool->bitmap_cnt / 4;
	cnt_rest = pool->bitmap_cnt % 4;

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

void dump_olx(FILE *fp)
{
	fputs("olx:\n", fp);
	dump_pool(all_pools, fp);
}
