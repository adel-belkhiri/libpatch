#ifndef LIBPATCH_CORE_GLOBAL_H
#define LIBPATCH_CORE_GLOBAL_H

#include <stdio.h>

#include <libpatch/patch.h>

#include "utils/list.h"

extern bool library_initialized;
extern bool enable_wxe;
extern size_t hash_table_bucket_count;
extern char **debuginfo_paths;
extern struct cds_hlist_head *all_patches;
extern struct cds_hlist_head *patches_addresses_lookup;
extern struct cds_list_head patches_to_disable;
extern struct cds_list_head patches_to_enable;
extern struct cds_list_head patches_to_reclaim;

extern patch_status init_global(void);
extern void fini_global(void);
extern void dump_global(FILE *fp);

#endif
