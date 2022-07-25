/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>
#include <unistd.h>

#include "core/const.h"
#include "mem/page-allocator.h"

static void *fmap(size_t size, int prot, int flags, int fd)
{
	return mmap(NULL, size, prot, flags, fd, 0);
}

static void *fmap_fixed(void *at, size_t size, int prot, int flags, int fd)
{
	return mmap(at, size, prot, flags | MAP_FIXED_NOREPLACE, fd, 0);
}

static void *vmap(size_t size, int prot, int flags)
{
	int fd;
	void *ret;

	fd = memfd_create("libpatch", 0);

	if (fd < 0) {
		ret = MAP_FAILED;
	} else {
		ftruncate(fd, size);
		ret = fmap(size, prot, flags, fd);
		close(fd);
	}

	return ret;
}

static void *vmap_fixed(void *at, size_t size, int prot, int flags)
{
	int fd;
	void *ret;

	fd = memfd_create("libpatch", 0);

	if (fd < 0) {
		ret = MAP_FAILED;
	} else {
		ftruncate(fd, size);
		ret = fmap_fixed(at, size, prot, flags, fd);
		close(fd);
	}

	return ret;
}

static void *fmap_hijack(void *at, size_t size, int prot, int flags, int fd)
{
	write(fd, at, size);
	return mmap(at, size, prot, flags | MAP_FIXED, fd, 0);
}

static void *alloc_page_wxorx(uint flags, size_t size, uptr at, void **execute_only)
{
	int fd;
	void *wr_only;
	void *ex_only;

	fd      = memfd_create("libpatch", 0);
	wr_only = MAP_FAILED;

	if (unlikely(fd < 0)) {
		goto out;
	}

	if (ftruncate(fd, size) < 0) {
		goto bad_truncate;
	}

	if (flags & ALLOC_PAGE_FIXED) {
		if (flags & ALLOC_PAGE_HIJACK) {
			ex_only = fmap_hijack(cast(void*, at), size,
					      PROT_READ | PROT_EXEC, MAP_SHARED, fd);
		} else {
			ex_only = fmap_fixed(cast(void*, at), size,
					     PROT_READ | PROT_EXEC, MAP_SHARED, fd);
		}
	} else {
		ex_only = fmap(size, PROT_READ | PROT_EXEC, MAP_SHARED, fd);
	}

	if (MAP_FAILED == ex_only) {
		goto bad_ex_map;
	}

	wr_only = fmap(size, PROT_READ | PROT_WRITE, MAP_SHARED, fd);

	if (MAP_FAILED == wr_only) {
		munmap(ex_only, size);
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
	int prot;
	void *ret;
	size_t size;

	size = page_cnt * system_page_size;

	if (flags & ALLOC_PAGE_WXORX) {
		return alloc_page_wxorx(flags, size, at, execute_only);
	}

	prot = PROT_READ | PROT_WRITE;

	if (execute_only) {
		prot |= PROT_EXEC;
	}

	if (flags & ALLOC_PAGE_FIXED) {
		ret = vmap_fixed(cast(void*, at), size, prot, MAP_PRIVATE);
	} else {
		ret = vmap(size, prot, MAP_PRIVATE);
	}

	if (execute_only) {
		*execute_only = ret;
	}

	return ret;
}
