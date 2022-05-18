/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * Dummy pages allocator.  Primary usage is for OLX buffers to be seperated from
 * the heap.
 */

#include <sys/mman.h>

#include "core/const.h"
#include "mem/alloc.h"
#include "mem/allocator.h"

struct header {
	size_t size;
	char   blob[];
};

struct page_entry {
	struct page_entry *next;
	size_t             size;
};

static struct page *make_page(struct allocator *allocator)
{
	struct page *new_page;
	struct page_entry *first_entry;

	first_entry = mmap(NULL, system_page_size, allocator->default_prot,
			   MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);

	first_entry->next = NULL;
	first_entry->size = system_page_size;

	new_page = xmalloc(sizeof(*new_page));

	new_page->start       = first_entry;
	new_page->first_entry = first_entry;
	new_page->next        = allocator->pages;

	allocator->pages      = new_page;

	return new_page;
}

#define align_to_type(size, type)					\
	({								\
		static_assert_pow2(sizeof(type));			\
		((sizeof(type) + ((size) & ~(sizeof(type) - 1))));	\
	})

void *allocator_alloc(struct allocator *allocator, size_t size)
{
	struct header *header;
	struct page *page;
	struct page_entry *entry, **pentry;
	size_t real_size, left;

	real_size = align_to_type(sizeof(struct header) + size, struct header);

	assert(real_size < system_page_size - sizeof(struct page_entry));

	for (page=allocator->pages; page; page=page->next) {

		for (pentry=&(page->first_entry); (entry=*pentry); pentry=&entry->next) {

			if (entry->size <= real_size) {
				continue;
			}

			left = entry->size - real_size;

			if (left < sizeof(struct page_entry)) {
				real_size += left;
				left       = 0;
			}

			goto found;
		}
	}

	/* No page with enough memory. */
	page   = make_page(allocator);
	pentry = &page->first_entry;
	entry  = *pentry;
	left   = entry->size - real_size;
found:
	if (0 == left) {
		*pentry = entry->next;
	} else {

		struct page_entry *forward;

		forward       = cast(void*, entry) + real_size;
		forward->next = entry->next;
		forward->size = left;
		*pentry       = forward;
	}

	header       = cast(struct header*, entry);
	header->size = real_size;

	return header->blob;
}

static bool pointer_in_page(uptr page, uptr ptr)
{
	return page == (ptr & ~(system_page_size - 1));
}

void allocator_free(struct allocator *allocator, void *ptr, u8 poison)
{
	struct header *header;
	struct page *page;
	struct page_entry *new_entry;
	struct page_entry *entry, **pentry;

	header = container_of(ptr, struct header, blob);

	new_entry       = cast(struct page_entry*, header);
	new_entry->size = header->size;

	for (page=allocator->pages; page; page=page->next) {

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

void allocator_drop_all(struct allocator *allocator)
{
	for (struct page *page=allocator->pages; page;) {

		struct page *old;

		if (page->first_entry != page->start ||
		    page->first_entry->size != system_page_size) {
			/* TODO: Return error in patch_fini() instead. */
			panic("Some allocation were not returned");
		}

		old  = page;
		page = page->next;

		munmap(old->first_entry, system_page_size);
		xfree(old);
	}

	allocator->pages = NULL;
}
