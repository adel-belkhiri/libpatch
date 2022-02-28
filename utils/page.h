#ifndef LIBPATCH_UTILS_PAGE_H
#define LIBPATCH_UTILS_PAGE_H

__const
static inline void *align_to_page(uptr addr)
{
	return cast(void*, addr & ~(PAGE_SIZE - 1));
}

__const
static inline void *align_to_cache_line(uptr addr)
{
	/* TODO: Define CACHE_LINE_SIZE */
	return cast(void*, addr & ~(64 - 1));
}

extern int make_region_rwx(uptr start, size_t size);

#endif
