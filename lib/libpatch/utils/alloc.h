/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_UTILS_ALLOC_H
#define LIBPATCH_UTILS_ALLOC_H

extern void *malloc(size_t size);
extern void *calloc(size_t nmemb, size_t size);
extern void *realloc(void *ptr, size_t size);
extern void free(void *ptr);
extern int posix_memalign(void **memptr, size_t alignment, size_t size);
extern void _exit(int status);

static inline void *xmalloc(size_t size)
{
	void *ptr;

	ptr = calloc(1, size);

	if (unlikely(NULL == ptr)) {
		_exit(1);
	}

	return ptr;
}

static inline void *xcalloc(size_t nmemb, size_t size)
{
	void *ptr;

	ptr = calloc(nmemb, size);

	if (unlikely(NULL == ptr)) {
		_exit(1);
	}

	return ptr;
}

static inline void *xrealloc(void *ptr, size_t size)
{
	void *saved_ptr;

	saved_ptr = ptr;

	ptr = realloc(saved_ptr, size);

	if (unlikely(NULL == ptr)) {
		_exit(1);
	}

	return ptr;
}

static inline void *xmemalign(size_t alignment, size_t size)
{
	void *ptr;
	int err;

	err = posix_memalign(&ptr, alignment, size);

	if (unlikely(0 != err)) {
		_exit(1);
	}

	return ptr;
}

static inline void xfree(void *ptr)
{
	free(ptr);
}

#define malloc(...)          static_assert(false, "Use xmalloc")
#define calloc(...)          static_assert(false, "Use xcalloc")
#define realloc(...)         static_assert(false, "Use xrealloc")
#define posix_memalign(...)  static_assert(false, "Use xmemalign")

#endif
