/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_WXE_H
#define LIBPATCH_CORE_WXE_H

#include <libpatch/patch.h>

struct wxe_map;

struct wxe_addr {
	uptr wr;
	uptr ex;
};

extern patch_status init_wxe(void);
extern void fini_wxe(void);

extern patch_status wxe_scan(uptr start, uptr end, const char *name);
extern void wxe_report(void *ex, void *wr, size_t size);
extern struct wxe_map *wxe_try_alloc_map(void);
extern void wxe_register_map(struct wxe_map *map, void *ex, void *wr, size_t size);

extern void wxe_addresses_pair(struct wxe_addr *wxe, uptr exec);
extern void wxe_addresses_init(struct wxe_addr *wxe);

extern void dump_wxe(FILE *fp);

#endif
