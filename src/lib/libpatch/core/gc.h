/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_GC_H
#define LIBPATCH_CORE_GC_H

#include <libpatch/patch.h>

typedef u32 gc_mod;

struct pflow;

struct mod_region {
	uptr           begin;
	size_t         size;
	struct pflow  *pflow;
};

extern struct pflow *make_pflow(void);
extern void drop_pflow(struct pflow *pflow);
extern void chain_pflow(struct pflow *pflow, uptr begin, size_t size);
extern void annotate_pflow(struct pflow *pflow, void *data, void (*reclaim)(void*));

extern patch_status init_gc(void);
extern void fini_gc(void);

extern gc_mod gc_register_module(const char *name, void (*reclaim)(struct mod_region *, size_t));
extern void gc_add_pool(gc_mod mod, uptr begin, size_t size);
extern bool gc_try_add_pool(gc_mod mod, uptr begin, size_t size);

extern void gc_mark(struct pflow *pflow);

#endif
