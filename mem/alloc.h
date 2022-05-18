/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_MEM_ALLOC_H
#define LIBPATCH_MEM_ALLOC_H

extern void *malloc(size_t size);
extern void *calloc(size_t nmemb, size_t size);
extern void *realloc(void *ptr, size_t size);
extern void free(void *ptr);

extern void *xmalloc(size_t size) __alloc_size(1) __malloc(free, 1) __return_notnull;
extern void *xcalloc(size_t nmemb, size_t size) __alloc_size(1, 2) __malloc(free, 1) __return_notnull;
extern void *xrealloc(void *ptr, size_t size) __return_notnull;
extern void *xmemalign(size_t alignment, size_t size) __return_notnull;

#define xfree(PTR) free(PTR)

#define zalloc(type)     xcalloc(1, sizeof(type))

#define malloc(...)   static_assert(false, "Use xmalloc")
#define calloc(...)   static_assert(false, "Use xcalloc")
#define realloc(...)  static_assert(false, "Use xrealloc")

#endif
