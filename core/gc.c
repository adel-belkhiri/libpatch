/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dirent.h>
#include <fcntl.h>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/wait.h>

#include <libunwind-ptrace.h>

#include "core/internal.h"
#include "utils/buf.h"

struct gc_region {
	void (*hook)(uptr, size_t);
	uptr start;
	size_t size;
};

static struct gc_region *regions;

patch_err init_gc(void)
{
	buf_new(regions);

	return PATCH_OK;
}

patch_err fini_gc(void)
{
	patch_gc();
	buf_del(regions);
	return PATCH_OK;
}

void mark_region_for_gc(uptr start, size_t size,
			void (*after_gc)(uptr, size_t))
{
	struct gc_region *region = buf_alloc(regions);

	region->start = start;
	region->size  = size;
	region->hook  = after_gc;
}

static void run_hooks(void)
{
	struct gc_region *it;

	buf_for_each(it, regions) {
		it->hook(it->start, it->size);
	}
}

static int wait_for_thread(void *nil, pid_t tid)
{
	(void)nil;

	unw_addr_space_t as;
	void *handle;
	unw_cursor_t cur;

	as     = unw_create_addr_space(&_UPT_accessors, 0);
	handle = _UPT_create(tid);

	unw_init_remote(&cur, as, handle);

	_UPT_destroy(handle);

	unw_destroy_addr_space(as);

	return 0;
}

static patch_err run_gc(void)
{
	apply_to_all_threads(wait_for_thread, NULL);
	return PATCH_OK;
}

__public
patch_err patch_gc(void)
{
	patch_err err;
	return PATCH_OK;

	err = run_gc();

	if (PATCH_OK == err) {
		run_hooks();
		buf_clear(regions);
	}

	return PATCH_OK;
}
