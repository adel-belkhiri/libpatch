/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_MEM_POOL_H
#define LIBPATCH_MEM_POOL_H

struct page_entry;

struct page {
	struct page       *next;
	void              *start;
	struct page_entry *first_entry;
};

struct pool {
	void       (*on_new_page)(void *begin, size_t size);
	const char  *name;
	struct page *pages;
	int          default_prot;
};

extern void *pool_alloc(struct pool *pool, size_t *size);
extern void  pool_free(struct pool *pool, void *ptr, size_t size, u8 poison);
extern void  pool_drop_all(struct pool *pool);

#endif
