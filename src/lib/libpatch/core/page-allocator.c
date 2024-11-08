/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <limits.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

#include "core/const.h"
#include "core/page-allocator.h"
#include "common/io.h"

static void fill_memfd_name(char *buf, size_t buf_size, const char *name)
{
	snprintf(buf, buf_size, "libpatch:%s", name);
}
#define fill_memfd_name(BUF, NAME) fill_memfd_name(BUF, sizeof(BUF), NAME)

static void *fmap(size_t size, int prot, int flags, int fd)
{
	return mmap(NULL, size, prot, flags, fd, 0);
}

static void *fmap_fixed(void *at, size_t size, int prot, int flags, int fd)
{
	void *addr = mmap(at, size, prot, flags | MAP_FIXED_NOREPLACE, fd, 0);

	/*
	 * This can happen if MAP_FIXED_NOREPLACE is not understand by the
	 * kernel.  In that case, the fixed location is not honored and we get
	 * wathever the kernel wants us to get.  We do not want that, so we
	 * discard the result and return MAP_FAILED.
	 */
	if (addr != at) {
		munmap(addr, size);
		return MAP_FAILED;
	}

	return addr;
}

static void *vmap(const char *name, size_t size, int prot, int flags)
{
	int fd;
	void *ret;
	char memfd_name[PATH_MAX];

	ret = MAP_FAILED;

	fill_memfd_name(memfd_name, name);

	fd = memfd_create(memfd_name, 0);

	if (fd < 0) {
		goto failed_memfd;
	}

	if (safe_ftruncate(fd, size) < 0) {
		goto out;
	}

	ret = fmap(size, prot, flags, fd);
out:
	close(fd);
failed_memfd:
	return ret;
}

static void *vmap_fixed(const char *name, void *at,
			size_t size, int prot, int flags)
{
	int fd;
	void *ret;
	char memfd_name[PATH_MAX];

	ret = MAP_FAILED;

	fill_memfd_name(memfd_name, name);

	fd = memfd_create(memfd_name, 0);

	if (fd < 0) {
		goto failed_memfd;
	}

	if (safe_ftruncate(fd, size) < 0) {
		goto out;
	}

	ret = fmap_fixed(at, size, prot, flags, fd);
out:
	close(fd);
failed_memfd:
	return ret;
}

static void *fmap_hijack(void *at, size_t size, int prot, int flags, int fd)
{
	full_write(fd, at, size);
	return mmap(at, size, prot, flags | MAP_FIXED, fd, 0);
}

static void *alloc_page_wxorx(const char *name,
			      uint flags, size_t size, uptr at,
			      void **execute_only)
{
	int fd;
	void *wr_only;
	void *ex_only;
	char memfd_name[PATH_MAX];

	fill_memfd_name(memfd_name, name);

	fd      = memfd_create(memfd_name, 0);
	wr_only = MAP_FAILED;

	if (unlikely(fd < 0)) {
		goto out;
	}

	if (safe_ftruncate(fd, size) < 0) {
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

void *alloc_page(const char *name, uint flags, size_t page_cnt, uptr at, void **execute_only)
{
	int prot;
	void *ret;
	size_t size;

	size = page_cnt * system_page_size;

	if (flags & ALLOC_PAGE_WXORX) {
		return alloc_page_wxorx(name, flags, size, at, execute_only);
	}

	prot = PROT_READ | PROT_WRITE;

	if (execute_only) {
		prot |= PROT_EXEC;
	}

	if (flags & ALLOC_PAGE_FIXED) {
		ret = vmap_fixed(name, cast(void*, at), size, prot, MAP_PRIVATE);
	} else {
		ret = vmap(name, size, prot, MAP_PRIVATE);
	}

	if (execute_only) {
		*execute_only = ret;
	}

	return ret;
}
