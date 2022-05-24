/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include "core/internal.h"
#include "mem/page-allocator.h"
#include "utils/vhash.h"

struct pool {
	struct pool *next;
	const char  *name;
	void        *write;
	void        *exec;
	u64          size;
};

struct pool *pools = NULL;

static void add_pool(struct pool *pool)
{
	pool->next = pools;
	pools      = pool;
}

static patch_err add_after_null_pool(void)
{
	FILE *maps, *min_addr;
	patch_err err;
	ssize_t nread;
	size_t n;
	void *begin, *end;
	char *line;
	u64 pool_size;
	void *pool_write, *pool_exec;

	maps = fopen("/proc/self/maps", "r");

	if (NULL == maps) {
		goto out;
	}

	min_addr = fopen("/proc/sys/vm/mmap_min_addr", "r");

	if (NULL == min_addr) {
		goto failed_min_addr;
	}

	static_assert(sizeof(long unsigned) == sizeof(begin),
		      "Invalid sizeof begin");
	fscanf(min_addr, "%lu", cast(long unsigned*, &begin));

	line = NULL;
	n    = 0;

	while ((nread = getline(&line, &n, maps)) != -1) {

		sscanf(line, "%p-%*p", &end);

		break;
	}

	free(line);

	pool_size = end - begin;

	assert(0 == (pool_size & (system_page_size - 1)));

	pool_write = alloc_page(ALLOC_PAGE_FIXED | ALLOC_PAGE_WXORX,
				pool_size / system_page_size,
				cast(uptr, begin),
				&pool_exec);

	if (MAP_FAILED != pool_write) {

		struct pool *pool;

		pool = xmalloc(sizeof(*pool));

		pool->name  = "null";
		pool->write = pool_write;
		pool->exec  = pool_exec;
		pool->size  = pool_size;

		add_pool(pool);

		err = PATCH_OK;
	} else {
		err = PATCH_ESYS;
	}

	fclose(min_addr);
failed_min_addr:
	fclose(maps);
out:
	return err;
}

static patch_err add_lib_pool(void)
{
	struct pool *pool;

	assert(pools);

	pool = xmalloc(sizeof(*pool));

	pool->name = "lib";
	pool->size = pools->size;

	pool->write = alloc_page(ALLOC_PAGE_WXORX,
				 pool->size / system_page_size,
				 0,
				 &pool->exec);

	add_pool(pool);

	return PATCH_OK;
}

patch_err init_trampoline(void)
{
	patch_err err;

	err = add_after_null_pool();

	if (PATCH_OK != err) {
		goto out;
	}

	err = add_lib_pool();
out:
	return err;
}

void fini_trampoline(void)
{
	/*
	 * FIXME: Things are much more complex than that.
	 *
	 * We need to make sure that no thread is running in any trampoline.
	 * Since we know that all threads can not enter any trampoline, we could
	 * just wait a period of time for all of them that are in one to get
	 * out.  This is of course an ad-hoc solution.
	 *
	 * A more robust solution would be to use ptrace(2) to synchronize the
	 * threads in some way and check if they are in a trampoline by looking
	 * at their program counter.  Checking of the program counter is not
	 * enough, we must also make sure that a thread is a not currently in a
	 * signal handler that will return to a trampoline.
	 */
	for (struct pool *pool=pools; pool;) {

		struct pool *tmp;

		munmap(pool->write, pool->size);

		/* Could be the same if W^X is disabled. */
		if (pool->exec != pool->write) {
			munmap(pool->exec, pool->size);
		}

		tmp = pool->next;

		xfree(pool);

		pool = tmp;
	}

	pools = NULL;
}

static bool can_reach(void *base, struct pool *pool)
{
	ptrdiff_t jmp_rel;

	jmp_rel = pool->exec - base;

	return ((MAX_NEG_JMP_REL <= jmp_rel) &&
		(jmp_rel <= MAX_POS_JMP_REL));
}

static patch_err acquire_from_pool(struct pool *pool, void *base,
				   struct jmp_pattern *pat,
				   size_t size, uptr *wr, uptr *ex)
{
	ptrdiff_t d1, d2, d, off;

	d1 = pool->exec - base;
	d2 = (pool->exec + pool->size - size) - base;

	d   = (d1 + d2) / 2;
	off = (base + d) - pool->exec;

	assert(off > 0);

	assert(cast(u64, off) < pool->size);

	*wr = cast(uptr, pool->write + off);
	*ex = cast(uptr, pool->exec  + off);

	return PATCH_OK;
}

patch_err acquire_trampoline(void *base, struct jmp_pattern *pat,
			     size_t size, size_t align, uptr *wr, uptr *ex)
{
	for (struct pool *pool=pools; pool; pool=pool->next) {

		if (!can_reach(base, pool)) {
			continue;
		}

		return acquire_from_pool(pool, base, pat, size, wr, ex);
	}

	return PATCH_EFAIL;
}
