/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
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
	int         fd;
	void       *handle;
	u64         size;
	off_t       offset;
};

static struct map *maps_list;

#define for_each_map(ID)				\
	for (struct map *ID=maps_list; ID; ID=ID->next)

#define ALLOC_PAGE_FLAGS						\
	(ALLOC_PAGE_WXORX | ALLOC_PAGE_FIXED | ALLOC_PAGE_HIJACK)

static bool is_module_main_program(const char *path)
{
	char self_exe[PATH_MAX];

	if (NULL == realpath("/proc/self/exe", self_exe)) {
		panic("could not resolve /proc/self/exe - %m");
	}

	return streq(self_exe, path);
}

static void make_map(void *executable, u64 size, off_t offset, const char *path)
{
	struct map *map;
	char name[128];
	void *handle;
	int fd;

	map = xmalloc(sizeof(struct map));

	snprintf(name, sizeof(name), "wxe:%p", executable);

	if (path) {
		/* This ought to prevent other from unloading the pages. */
		handle = dlopen(path, RTLD_LAZY | RTLD_NOLOAD);

		if (!handle) {

			if (is_module_main_program(path)) {
				handle = dlopen(NULL, RTLD_LAZY | RTLD_NOLOAD);
			}


			/*
			 * FIXME: This is possible and we should not panic!
			 */
			if (!handle){
				panic("failed to dlopen() module: %s - %s",
				      path, dlerror());
			}
		}

		/* This ought to prevent the kernel from deleting the anode. */
		fd = open(path, O_RDONLY);

		/*
		 * FIXME: This is possible and we should not panic!
		 */
		if (fd < 0) {
			panic("failed open path: %s - %m", path);
		}
	} else {
		handle = NULL;
		fd     = -1;
	}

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
			panic("mprotect() on %s: %m", path);
		}
	}

	map->handle = handle;
	map->fd     = fd;
	map->size   = size;
	map->offset = offset;
	map->next   = maps_list;
	maps_list   = map;
}

static void restore_original_map(void *at, u64 size,
				 int fd, off_t offset)
{
	if (fd < 0) {
		return;
	}

	/*
	 * Swap physical page.
	 *
	 * Is this really okay to do?  All patches have been reverted.  So all
	 * executable pages in the program are the same as it was before
	 * Libpatch start messing thing around.
	 *
	 * Now this mmap() only changes the anode of the pages so that the
	 * orignal pages, backed by a file and shared accross processes, is used
	 * instead of the COW copies we have now.  Thus, this is a memory
	 * optimization to ensure that Libpatch leaves the process as it was at
	 * the begining.
	 *
	 * Now, since the current pages and the pages on disk should be the
	 * same, it ought to be save to restore the pages, even on ARM, without
	 * any synchronization right?
	 *
	 * But what about if the pages on disk have changed since the COW and
	 * this swapping?
	 */
	mmap(at, size,
	     PROT_READ | PROT_EXEC,
	     MAP_PRIVATE | MAP_FIXED,
	     fd, offset);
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
				     map->fd, map->offset);
	} else {
		mprotect(map->executable, map->size,
			 PROT_READ | PROT_EXEC);
	}

	if (map->executable != map->writable) {
		munmap(map->writable, map->size);
	}

	if (map->handle) {
		dlclose(map->handle);
	}

	if (map->fd >= 0) {
		close(map->fd);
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

patch_status wxe_register_range(uptr start, uptr end)
{
	FILE *fp;
	char *line = NULL;
	size_t capacity = 0;
	patch_status status = PATCH_ERR_LOCATION;

	/* Match MallocSan's current single-mapping patch configuration. */
	if (enable_wxe) {
		return push_error(PATCH_ERR_INVAL, "generated code requires WXE disabled", NULL);
	}
	for_each_map(map) {
		uptr begin = cast(uptr, map->executable);
		if (begin <= start && end <= begin + map->size) {
			return PATCH_OK;
		}
	}
	fp = fopen("/proc/self/maps", "r");
	if (!fp) {
		return push_error(PATCH_ERR_SYS, "cannot read executable mappings", NULL);
	}
	while (getline(&line, &capacity, fp) > 0) {
		uptr begin, finish;
		char perms[5];
		if (sscanf(line, "%" SCNxPTR "-%" SCNxPTR " %4s",
			   &begin, &finish, perms) != 3) {
			continue;
		}
		if (begin <= start && end <= finish &&
		    perms[0] == 'r' && perms[2] == 'x' && perms[3] == 'p') {
			/*
			 * Generated code is caller-owned. Keep its live bytes on
			 * teardown, without restoring a possibly different file image.
			 */
			make_map(cast(void *, begin), finish - begin, 0, NULL);
			status = PATCH_OK;
			break;
		}
	}
	free(line);
	fclose(fp);
	if (status != PATCH_OK) {
		return push_error(status, "generated function needs one readable executable private mapping", NULL);
	}
	return PATCH_OK;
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
	map->fd         = -1;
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
		"\t#:fd          %d\n"
		"\t#:path-offset 0x%jx\n"
		"\t#:executable  %p-%p\n"
		"\t#:writable    %p-%p\n",
		map->fd,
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
