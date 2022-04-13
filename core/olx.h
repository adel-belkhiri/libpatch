#ifndef LIBPATCH_CORE_OLX_H
#define LIBPATCH_CORE_OLX_H

#include "libpatch/patch.h"

struct olx_entry {
	struct {
		uptr   begin;
		size_t size;
	} __aligned(64);

	/* Align to avoid false sharing. */
	u64 ref_cnt;
};

static inline struct olx_entry *copy_olx_entry(struct olx_entry *entry)
{
	++entry->ref_cnt;

	return entry;
}

extern patch_err init_olx(void);
extern void fini_olx(void);
extern struct olx_entry *make_olx_entry(size_t size);
extern void drop_olx_entry(struct olx_entry *entry);
extern void *get_tls_olx(void);

#endif
