/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.comx>
 *
 * core/global.c - Global states.
 */

#include <libpatch/patch.h>

#include "core/global.h"
#include "utils/buf.h"

bool library_initialized = false;
bool enable_wxe = false;
size_t hash_table_bucket_count = (1 << 12);
struct cds_hlist_head *all_patches = NULL;
struct cds_hlist_head *patches_addresses_lookup = NULL;
char **debuginfo_paths = NULL;
CDS_LIST_HEAD(patches_to_disable);
CDS_LIST_HEAD(patches_to_enable);
CDS_LIST_HEAD(patches_to_reclaim);

patch_status init_global(void)
{
	all_patches = xcalloc(hash_table_bucket_count,
			      sizeof(struct cds_hlist_head));

	patches_addresses_lookup = xcalloc(hash_table_bucket_count,
					   sizeof(struct cds_hlist_head));

	buf_new(debuginfo_paths);

	return PATCH_OK;
}

void fini_global(void)
{
	char **path;

	for (size_t k=0; k<hash_table_bucket_count; ++k) {
		assert(cds_hlist_head_empty(&all_patches[k]));
	}
	xfree(all_patches);

	for (size_t k=0; k<hash_table_bucket_count; ++k) {
		assert(cds_hlist_head_empty(&patches_addresses_lookup[k]));
	}
	xfree(patches_addresses_lookup);

	buf_for_each(path, debuginfo_paths) {
		free(*path);
	}

	buf_del(debuginfo_paths);

	library_initialized = false;
}

void dump_global(FILE *fp)
{
	fprintf(fp,
		"core/global:\n"
		"\t#:wxe-enabled?            %d\n"
		"\t#:hash-table-bucket-count %zu\n"
		"\t#:debuginfo-paths         ",
		enable_wxe,
		hash_table_bucket_count);

	if (buf_cnt(debuginfo_paths)) {
		char **path;
		buf_for_each(path, debuginfo_paths) {
			fprintf(fp, "%s:", *path);
		}
		fputc('\n', fp);
	} else {
		fputs("nil\n", fp);
	}

	fputc('\n', fp);
}
