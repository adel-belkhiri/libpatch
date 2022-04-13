/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <unistd.h>

#include "core/internal.h"

size_t system_page_size;
size_t cache_l1_size;

#define define_const(var, name) var = sysconf(name)

patch_err init_const(void)
{
	define_const(system_page_size, _SC_PAGESIZE);
	define_const(cache_l1_size, _SC_LEVEL1_DCACHE_SIZE);

	return PATCH_OK;
}
