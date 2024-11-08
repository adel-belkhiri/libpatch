/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_UTILS_BV_H
#define LIBPATCH_UTILS_BV_H

#include "utils/alloc.h"

typedef struct bytevector {
	size_t size;
	size_t capacity;
	u8    *bytes;
} bv_t;

cattr_no_profile
static inline void init_bytevector(bv_t *bv, size_t N)
{
	bv->size     = 0;
	bv->capacity = N;
	bv->bytes    = xmalloc(N);
}

cattr_no_profile
static inline void reset_bytevector(bv_t *bv)
{
	xfree(bv->bytes);

	bv->size     = 0;
	bv->capacity = 0;
	bv->bytes    = NULL;
}

cattr_no_profile
static inline bv_t *make_bytevector(size_t N)
{
	bv_t *bv = xmalloc(sizeof(bv_t));

	init_bytevector(bv, N);

	return bv;
}

cattr_no_profile
static inline void drop_bytevector(bv_t *bv)
{
	reset_bytevector(bv);
	xfree(bv);
}

cattr_no_profile
static inline void grow_bytevector(bv_t *bv, size_t N)
{
	bv->capacity += N;
	bv->bytes = xrealloc(bv->bytes, bv->capacity);
}

cattr_no_profile
static inline void shrink_bytevector(bv_t *bv, size_t N)
{
	assert(N < bv->capacity);
	bv->size = N;
}

cattr_no_profile
static inline void push_bytevector(bv_t *bv, const void *bytes, size_t size)
{
	if (bv->capacity - bv->size < size) {
		grow_bytevector(bv, size + 1);
	}

	memcpy(bv->bytes + bv->size, bytes, size);

	bv->size += size;
}

#endif
