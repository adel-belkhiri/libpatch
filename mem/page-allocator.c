/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>
#include <unistd.h>

#include "core/const.h"
#include "mem/page-allocator.h"

static void *vmap(size_t length, int prot, int flags)
{
	return mmap(NULL, length, prot, flags | MAP_ANONYMOUS, -1, 0);
}

static void *vmap_fixed(void *at, size_t length, int prot, int flags)
{
	return mmap(at, length, prot,
		    flags | MAP_FIXED_NOREPLACE | MAP_ANONYMOUS,
		    -1 ,0);
}

static void *fmap(size_t length, int prot, int flags, int fd)
{
	return mmap(NULL, length, prot, flags, fd, 0);
}

static void *fmap_fixed(void *at, size_t length, int prot, int flags, int fd)
{
	return mmap(at, length, prot, flags | MAP_FIXED_NOREPLACE, fd, 0);
}

static void *fmap_hijack(void *at, size_t length, int prot, int flags, int fd)
{
	write(fd, at, length);
	return mmap(at, length, prot, flags | MAP_FIXED, fd, 0);
}

static void *alloc_page_wxorx(uint flags, size_t page_cnt, uptr at, void **execute_only)
{
	int fd;
	void *wr_only;
	void *ex_only;
	size_t length;

	length  = page_cnt * system_page_size;
	fd      = memfd_create("libpatch", 0);
	wr_only = MAP_FAILED;

	if (unlikely(fd < 0)) {
		goto out;
	}

	if (ftruncate(fd, length) < 0) {
		goto bad_truncate;
	}

	if (flags & ALLOC_PAGE_FIXED) {
		if (flags & ALLOC_PAGE_HIJACK) {
			ex_only = fmap_hijack(cast(void*, at), length,
					      PROT_READ | PROT_EXEC, MAP_SHARED, fd);
		} else {
			ex_only = fmap_fixed(cast(void*, at), length,
					     PROT_READ | PROT_EXEC, MAP_SHARED, fd);
		}
	} else {
		ex_only = fmap(length, PROT_READ | PROT_EXEC, MAP_SHARED, fd);
	}

	if (MAP_FAILED == ex_only) {
		goto bad_ex_map;
	}

	wr_only = fmap(length, PROT_READ | PROT_WRITE, MAP_SHARED, fd);

	if (MAP_FAILED == wr_only) {
		munmap(ex_only, length);
		ex_only = MAP_FAILED;
		goto bad_wr_map;
	}

	*execute_only = ex_only;

bad_wr_map:
bad_ex_map:
bad_truncate:
	close(fd);
out:
	return wr_only;
}

void *alloc_page(uint flags, size_t page_cnt, uptr at, void **execute_only)
{
	if (flags & ALLOC_PAGE_WXORX) {
		return alloc_page_wxorx(flags, page_cnt, at, execute_only);
	}

	if (flags & ALLOC_PAGE_FIXED) {
		return vmap_fixed(cast(void*, at), page_cnt, PROT_READ | PROT_WRITE,
				  MAP_PRIVATE);
	}

	return vmap(page_cnt, PROT_READ | PROT_WRITE, MAP_PRIVATE);
}
