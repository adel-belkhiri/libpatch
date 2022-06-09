/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_UTILS_BV_H
#define LIBPATCH_UTILS_BV_H

#include "mem/alloc.h"

typedef struct bytevector {
	size_t cnt;
	size_t capacity;
	u8 bytes[];
} bv_t;

struct resolve {
	size_t at;
	u8 align;
};

__no_profile
static inline bv_t *make_bytevector(size_t N)
{
	bv_t *bv     = xmalloc(sizeof(*bv) + N);
	bv->cnt      = 0;
	bv->capacity = N;

	return bv;
}

__no_profile
static inline bv_t *grow_bytevector(bv_t *bv, size_t N)
{
	bv->capacity += N;
	return xrealloc(bv, sizeof(*bv) + bv->capacity);
}

__no_profile
static inline void reset_bytevector(bv_t *bv)
{
	bv->cnt = 0;
}

__no_profile
static inline bv_t *push_bytevector(bv_t *bv, void *bytes, size_t cnt)
{
	if (bv->capacity - bv->cnt < cnt) {
		bv->capacity = bv->cnt + cnt + 1;
		bv = xrealloc(bv, sizeof(*bv) + bv->capacity);
	}

	memcpy(bv->bytes + bv->cnt, bytes, cnt);

	bv->cnt += cnt;

	return bv;
}

#endif
