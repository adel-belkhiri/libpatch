/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <unistd.h>

#include "core/internal.h"

size_t system_page_size;
size_t cache_l1_size;
size_t cache_line_per_page;

#define define_const(var, name) var = sysconf(name)

patch_err init_const(void)
{
	define_const(system_page_size, _SC_PAGESIZE);
	define_const(cache_l1_size, _SC_LEVEL1_ICACHE_LINESIZE);

	if (cast(size_t, -1) == cache_l1_size) {
		define_const(cache_l1_size, _SC_LEVEL1_DCACHE_LINESIZE);
	}

	assert(system_page_size >= cache_l1_size);
	assert(cache_l1_size != 0);

	assert_pow2(system_page_size);
	assert_pow2(cache_l1_size);

	assert((system_page_size % cache_l1_size) == 0);

	cache_line_per_page = system_page_size / cache_l1_size;

	return PATCH_OK;
}
