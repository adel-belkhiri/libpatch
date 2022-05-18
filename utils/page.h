/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_UTILS_PAGE_H
#define LIBPATCH_UTILS_PAGE_H

#include "core/const.h"

__const
static inline void *align_to_page(uptr addr)
{
	return cast(void*, addr & ~(system_page_size - 1));
}

__const
static inline void *align_to_cache_line(uptr addr)
{
	return cast(void*, addr & ~(cache_l1_size - 1));
}

extern int make_region_rwx(uptr start, size_t size);

#endif
