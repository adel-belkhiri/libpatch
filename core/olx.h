#ifndef LIBPATCH_CORE_OLX_H
#define LIBPATCH_CORE_OLX_H

#include "libpatch/patch.h"

struct olx_entry {
	uptr   begin;
	size_t size;
	u64    *ref_cnt;
};

extern patch_err init_olx(void);
extern void fini_olx(void);
extern void init_olx_entry(struct olx_entry *entry, size_t size);
extern void fini_olx_entry(struct olx_entry *entry);
extern void copy_olx_entry(struct olx_entry *entry, struct olx_entry *copy);
extern void *get_tls_olx(void);

#endif
