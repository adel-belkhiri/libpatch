#ifndef LIBPATCH_MEM_ALLOCATOR_H
#define LIBPATCH_MEM_ALLOCATOR_H

struct page_entry;

struct page {
	struct page       *next;
	void              *start;
	struct page_entry *first_entry;
};

struct allocator {
	struct page *pages;
	int          default_prot;
};

extern void *allocator_alloc(struct allocator *allocator, size_t size);
extern void  allocator_free(struct allocator *allocator, void *ptr, u8 poison);
extern void  allocator_drop_all(struct allocator *allocator);

#endif
