/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2019 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * mem/alloc.c - Malloc family wrapper.
 */

#include <stdlib.h>

#include "mem/alloc.h"

#undef malloc
#undef calloc
#undef realloc
#undef free

void *xmalloc(size_t size)
{
	void *ptr;

	ptr = calloc(1, size);

	if (unlikely(NULL == ptr)) {
		exit(EXIT_FAILURE);
	}

	return ptr;
}

void *xcalloc(size_t nmemb, size_t size)
{
	void *ptr;

	ptr = calloc(nmemb, size);

	if (unlikely(NULL == ptr)) {
		exit(EXIT_FAILURE);
	}

	return ptr;
}

void *xrealloc(void *ptr, size_t size)
{
	void *saved_ptr;

	saved_ptr = ptr;

	ptr = realloc(saved_ptr, size);

	if (unlikely(NULL == ptr)) {
		exit(EXIT_FAILURE);
	}

	return ptr;
}

void *xmemalign(size_t alignment, size_t size)
{
	void *ptr;
	int err;

	err = posix_memalign(&ptr, alignment, size);

	if (unlikely(0 != err)) {
		exit(EXIT_FAILURE);
	}

	return ptr;
}

void xfree(void *ptr)
{
	free(ptr);
}
