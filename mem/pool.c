/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * mem/pool.c - Dummy pool allocator.  Primary usage is for OLX buffers to be
 * seperated from the heap and in the same pool.
 */

#include <sys/mman.h>

#include "core/const.h"
#include "mem/alloc.h"
#include "mem/page-allocator.h"
#include "mem/pool.h"

struct page_entry {
	struct page_entry *next;
	size_t             size;
};

static struct page *make_page(struct pool *pool)
{
	struct page *new_page;
	struct page_entry *first_entry;

	alloc_page(pool->name, 0, 1, 0, cast(void **, &first_entry));

	first_entry->next = NULL;
	first_entry->size = system_page_size;

	new_page = xmalloc(sizeof(*new_page));

	new_page->start       = first_entry;
	new_page->first_entry = first_entry;
	new_page->next        = pool->pages;

	pool->pages = new_page;

	pool->on_new_page(first_entry, system_page_size);

	return new_page;
}

void *pool_alloc(struct pool *pool, size_t *psize)
{
	struct page *page;
	struct page_entry *entry, **pentry;
	size_t size, left;

	size = *psize;

	assert(size < system_page_size - sizeof(struct page_entry));

	for (page=pool->pages; page; page=page->next) {

		for (pentry=&(page->first_entry); (entry=*pentry); pentry=&entry->next) {

			if (entry->size <= size) {
				continue;
			}

			left = entry->size - size;

			if (left < sizeof(struct page_entry)) {
				size += left;
				left  = 0;
			}

			goto found;
		}
	}

	/* No page with enough memory. */
	page   = make_page(pool);
	pentry = &page->first_entry;
	entry  = *pentry;
	left   = entry->size - size;
found:
	if (0 == left) {
		*pentry = entry->next;
	} else {

		struct page_entry *forward;

		forward       = cast(void*, entry) + size;
		forward->next = entry->next;
		forward->size = left;
		*pentry       = forward;
	}

	*psize = size;

	return entry;
}

static bool pointer_in_page(uptr page, uptr ptr)
{
	return page == (ptr & ~(system_page_size - 1));
}

void pool_free(struct pool *pool, void *ptr, size_t size, u8 poison)
{
	struct page *page;
	struct page_entry *new_entry;
	struct page_entry *entry, **pentry;

	new_entry       = cast(struct page_entry*, ptr);
	new_entry->size = size;

	for (page=pool->pages; page; page=page->next) {

		if (!pointer_in_page(cast(uptr, page->start),
				     cast(uptr, ptr))) {
			continue;
		}

		break;
	}

	if (!page) {
		panic("Freeing of unknown pointer %p", ptr);
	}

	memset(cast(char*, new_entry) + sizeof(*new_entry),
	       poison, new_entry->size - sizeof(*new_entry));

	for (pentry=&(page->first_entry); (entry=*pentry); pentry=&entry->next) {

		uptr new_begin, new_end;
		uptr old_begin, old_end;

		new_begin = cast(uptr, new_entry);
		new_end   = new_begin + new_entry->size;

		old_begin = cast(uptr, entry);
		old_end   = old_begin + entry->size;

		if (new_begin > old_end) {
			continue;
		}

		if (new_begin == old_end) {

			/* Merge backward. */
			entry->size += new_entry->size;
			old_end     += new_entry->size;
			new_entry    = entry;

			for (entry=entry->next; entry; entry=entry->next) {
				if (old_end == cast(uptr, entry)) {
					new_entry->size += entry->size;
					old_end         += entry->size;
					continue;
				}

				break;
			}

		} else if (old_begin == new_end) {

			/* Merge forward. */
			new_entry->size += entry->size;
			new_end         += entry->size;

			for (entry=entry->next; entry; entry=entry->next) {
				if (new_end == cast(uptr, entry)) {
					new_entry->size += entry->size;
					new_end         += entry->size;
					continue;
				}

				break;
			}
		}

		break;
	}

	new_entry->next = entry;
	*pentry         = new_entry;
}

void pool_drop_all(struct pool *pool)
{
	for (struct page *page=pool->pages; page;) {

		struct page *old;

		if (page->first_entry != page->start ||
		    page->first_entry->size != system_page_size) {
			/* TODO: Return error instead. */
			panic("Some allocation were not returned");
		}

		old  = page;
		page = page->next;

		munmap(old->first_entry, system_page_size);
		xfree(old);
	}

	pool->pages = NULL;
}
