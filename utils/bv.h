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
	u8    *bytes;
} bv_t;

__no_profile
static inline bv_t *make_bytevector(size_t N)
{
	bv_t *bv     = xmalloc(sizeof(bv_t));
	bv->cnt      = 0;
	bv->capacity = N;
	bv->bytes    = xmalloc(N);

	return bv;
}

__no_profile
static inline void drop_bytevector(bv_t *bv)
{
	xfree(bv->bytes);
	xfree(bv);
}


__no_profile
static inline void grow_bytevector(bv_t *bv, size_t N)
{
	bv->capacity += N;
	bv->bytes = xrealloc(bv->bytes, bv->capacity);
}

__no_profile
static inline void reset_bytevector(bv_t *bv)
{
	bv->cnt = 0;
}

__no_profile
static inline void push_bytevector(bv_t *bv, const void *bytes, size_t cnt)
{
	if (bv->capacity - bv->cnt < cnt) {
		grow_bytevector(bv, cnt + 1);
	}

	memcpy(bv->bytes + bv->cnt, bytes, cnt);

	bv->cnt += cnt;
}

#endif
