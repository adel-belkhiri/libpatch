/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>

#include "core/internal.h"
#include "mem/page-allocator.h"

struct map {
	struct map *next;
	void       *writable;
	void       *executable;
	char       *hijacked;
	u64         size;
	off_t       offset;
};

static struct map *maps_list;

#define for_each_map(ID)				\
	for (struct map *ID=maps_list; ID; ID=ID->next)

#define ALLOC_PAGE_FLAGS						\
	(ALLOC_PAGE_WXORX | ALLOC_PAGE_FIXED | ALLOC_PAGE_HIJACK)

static void make_map(void *executable, u64 size,
		     off_t offset, char *hijacked)
{
	struct map *map;
	char name[128];

	map = xmalloc(sizeof(struct map));

	snprintf(name, sizeof(name), "wxe:%p", executable);

	if (enable_wxe) {
		map->writable = alloc_page(name,
					   ALLOC_PAGE_FLAGS,
					   size / system_page_size,
					   cast(uptr, executable),
					   &map->executable);
	} else {
		map->executable = executable;
		map->writable   = executable;

		if (mprotect(executable, size,
			     PROT_READ | PROT_WRITE | PROT_EXEC) < 0) {
			panic("mprotect() on %s: %m", hijacked);
		}
	}

	map->size     = size;
	map->hijacked = hijacked;
	map->offset   = offset;

	map->next = maps_list;
	maps_list = map;
}

static void restore_original_map(void *at, u64 size,
				 const char *pathname, off_t offset)
{
	int fd;

	if (!pathname) {
		return;
	}

	fd = open(pathname, O_RDONLY);

	if (fd < 0) {
		return;
	}

	/* Swap physical page. */
	mmap(at, size,
	     PROT_READ | PROT_EXEC,
	     MAP_PRIVATE | MAP_FIXED,
	     fd, offset);

	close(fd);
}

static void drop_map(struct map **pmap)
{
	struct map *map;

	map   = *pmap;
	*pmap = map->next;

	/*
	 * Note that we don't unmap the executable portion.
	 *
	 * We do however restore it.
	 */
	if (enable_wxe) {
		restore_original_map(map->executable, map->size,
				     map->hijacked, map->offset);
	} else {
		mprotect(map->executable, map->size,
			 PROT_READ | PROT_EXEC);
	}

	if (map->executable != map->writable) {
		munmap(map->writable, map->size);
	}

	if (map->hijacked) {
		xfree(map->hijacked);
	}

	xfree(map);
}

patch_err init_wxe(void)
{
	FILE *fmaps;
	char *line;
	size_t n;
	patch_err err;

	fmaps =	fopen("/proc/self/maps", "r");

	if (NULL == fmaps) {
		err = PATCH_ESYS;
		goto out;
	}

	line = NULL;
	n    = 0;

	while (0 < getline(&line, &n, fmaps)) {

		void *begin, *end;
		char ex_bit;
		char *path;
		off_t offset;
		int rd;

		path = NULL;

	        rd = sscanf(line, "%p-%p r-%cp %lx %*x:%*x %*u %ms\n",
			    &begin, &end, &ex_bit, &offset, &path);

		/*
		 * Executable mapping.
		 *
		 * It's possible that path is still NULL (rd == 4) but it's
		 * possible that &path was filled with the pathname of the
		 * mapping (rd == 5).
		 */
		if ('x' == ex_bit && rd >= 4) {
			make_map(begin, end - begin, offset, path);
		} else if (path) {
			xfree(path);
		}
	}

	xfree(line);
	fclose(fmaps);

	err = PATCH_OK;
out:
	return err;
}

void fini_wxe(void)
{
	while (maps_list) {
		drop_map(&maps_list);
	}
}

bool wxe_fill_writable(struct wxe_addr *wxe)
{
	void *addr = wxe->ex;

	for_each_map(map) {

		ptrdiff_t dist;

		dist = addr - map->executable;

		if ((0 <= dist) && (cast(u64, dist) < map->size)) {
			wxe->wr = map->writable + dist;
			return true;
		}
	}

	return false;
}

bool wxe_fill_executable(struct wxe_addr *wxe)
{
	void *addr = wxe->wr;

	for_each_map(map) {

		ptrdiff_t dist;

		dist = addr - map->writable;

		if ((0 <= dist) && (cast(u64, dist) < map->size)) {
			wxe->ex = map->executable + dist;
			return true;
		}
	}

	return false;
}
