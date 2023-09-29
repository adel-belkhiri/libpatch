/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

#include <dlfcn.h>

#include "core/const.h"
#include "core/global.h"
#include "core/last-error.h"
#include "core/page-allocator.h"
#include "core/wxe.h"
#include "utils/alloc.h"

struct map {
	struct map *next;
	void       *writable;
	void       *executable;
	char       *path;
	void       *handle;
	u64         size;
	off_t       offset;
};

static struct map *maps_list;

#define for_each_map(ID)				\
	for (struct map *ID=maps_list; ID; ID=ID->next)

#define ALLOC_PAGE_FLAGS						\
	(ALLOC_PAGE_WXORX | ALLOC_PAGE_FIXED | ALLOC_PAGE_HIJACK)

static void make_map(void *executable, u64 size, off_t offset, const char *path)
{
	struct map *map;
	char name[128];
	void *handle;

	map = xmalloc(sizeof(struct map));

	snprintf(name, sizeof(name), "wxe:%p", executable);

	if (enable_wxe) {
		if (path) {
			handle = dlopen(path, RTLD_LAZY | RTLD_NOLOAD);
			if (!handle) {
				panic("failed to dlopen() module: %s", path);
			}
		} else {
			handle = NULL;
		}
		map->handle   = handle;
		map->writable = alloc_page(name,
					   ALLOC_PAGE_FLAGS,
					   size / system_page_size,
					   cast(uptr, executable),
					   &map->executable);
	} else {
		map->handle     = NULL;
		map->executable = executable;
		map->writable   = executable;

		if (mprotect(executable, size,
			     PROT_READ | PROT_WRITE | PROT_EXEC) < 0) {
			panic("mprotect() on %s: %m", path);
		}
	}

	map->path   = path ? strdup(path) : NULL;
	map->size   = size;
	map->offset = offset;
	map->next   = maps_list;
	maps_list   = map;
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

	/*
	 * Swap physical page.
	 *
	 * FIXME: This should be done with stop of the world.
	 */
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
				     map->path, map->offset);
	} else {
		mprotect(map->executable, map->size,
			 PROT_READ | PROT_EXEC);
	}

	if (map->executable != map->writable) {
		munmap(map->writable, map->size);
	}

	if (map->path) {
		xfree(map->path);
	}

	if (map->handle) {
		dlclose(map->handle);
	}

	xfree(map);
}

patch_status wxe_scan(uptr mod_begin, uptr mod_end, const char *mod_name)
{
	FILE *fmaps;
	char *line;
	size_t n;
	patch_status ret = PATCH_BUG;

	fmaps = fopen("/proc/self/maps", "r");

	if (!fmaps) {
		ret = push_error(PATCH_ERR_SYS,
				 "error while opening file",
				 "#:file /proc/self/maps #:mode r #:error %s",
				 strerror(errno));
		goto out;
	}

	line = NULL;
	n    = 0;

	ret = PATCH_BUG;
	while (0 < getline(&line, &n, fmaps)) {

		void *begin, *end;
		char ex_bit;
		off_t offset;
		int rd;

	        rd = sscanf(line, "%p-%p r-%cp %lx %*x:%*x %*u\n",
			    &begin, &end, &ex_bit, &offset);

		if (4 != rd) {
			continue;
		}

		if ('x' != ex_bit) {
			continue;
		}

		if ((mod_begin <= cast(uptr, begin)) &&
		    (cast(uptr, end) < mod_end)) {
			make_map(begin, end - begin, offset, mod_name);
			ret = PATCH_OK;
		}
	}

	xfree(line);
	fclose(fmaps);
out:
	return ret;
}

patch_status init_wxe(void)
{
	return PATCH_OK;
}

void fini_wxe(void)
{
	while (maps_list) {
		drop_map(&maps_list);
	}
}

static inline bool in_map(void *begin, void *end, uptr exec)
{
	return ((cast(uptr, begin) <= exec) &&
		(exec < cast(uptr, end)));
}


void wxe_addresses_pair(struct wxe_addr *wxe, uptr exec)
{
	for_each_map(map) {

		ptrdiff_t dist;

		dist = cast(void*, exec) - map->executable;

		if ((0 <= dist) && (cast(u64, dist) < map->size)) {
			wxe->ex = exec;
			wxe->wr = cast(uptr, map->writable + dist);
			return;
		}
	}

	panic("could not find write page for address: %p", cast(void*, exec));
}

void wxe_report(void *ex, void *wr, size_t size)
{
	struct map *map;

	map = xmalloc(sizeof(struct map));

	map->handle     = NULL;
	map->executable = ex;
	map->writable   = wr;
	map->path       = NULL;
	map->size       = size;
	map->offset     = 0;

	map->next = maps_list;
	maps_list = map;
}

void wxe_addresses_init(struct wxe_addr *wxe)
{
	wxe->wr = 0;
	wxe->ex = 0;
}

static void dump_map(struct map *map, FILE *fp)
{
	if (!map) {
		return;
	}

	fprintf(fp,
		"\t#:path        %s\n"
		"\t#:path-offset 0x%jx\n"
		"\t#:executable  %p-%p\n"
		"\t#:writable    %p-%p\n",
		map->path,
		cast(intmax_t, map->offset),
		map->executable, map->executable + map->size,
		map->writable, map->writable + map->size);

	fputc('\n', fp);

	dump_map(map->next, fp);
}

void dump_wxe(FILE *fp)
{
	fputs("wxe:\n", fp);
	dump_map(maps_list, fp);
}
