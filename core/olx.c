/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * core/olx - OLX buffers allocator.
 */

#include <sys/mman.h>

#include <pthread.h>

#include "core/internal.h"
#include "mem/pool.h"

static gc_mod olx_gc;

static void add_pool(void *begin, size_t size)
{
	gc_add_pool(olx_gc, cast(uptr, begin), size);
}

static struct pool olx_pool = {
	.name         = "olx",
	.on_new_page  = add_pool,
	.default_prot =	PROT_READ | PROT_EXEC | PROT_WRITE,
};

static void reclaim_olxs(struct mod_region *regions, size_t regions_cnt)
{
	for (size_t i=0; i<regions_cnt; ++i) {
		drop_olx_buffer(cast(void*, regions[i].begin),
				regions[i].size);
	}
}

patch_err init_olx(void)
{
	olx_gc = gc_register_module("olx", reclaim_olxs);

	return PATCH_OK;
}

void fini_olx(void)
{
	pool_drop_all(&olx_pool);
}

void *make_olx_buffer(size_t *size)
{
	return pool_alloc(&olx_pool, size);
}

void drop_olx_buffer(void *olx, size_t size)
{
	pool_free(&olx_pool, olx, size, 0x00);
}
