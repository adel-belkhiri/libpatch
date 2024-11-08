/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_CORE_COMMON_H
#define LIBPATCH_CORE_COMMON_H

struct region {
	uptr   begin;
	size_t size;
};

cattr_const
static inline uptr region_end(const struct region *region)
{
	return region->begin + region->size;
}

#endif	/* LIBPATCH_CORE_COMMON_H */
