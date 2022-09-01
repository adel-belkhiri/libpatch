/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_GC_H
#define LIBPATCH_CORE_GC_H

#include "libpatch/patch.h"

extern patch_err init_gc(void);
extern patch_err fini_gc(void);

extern void mark_region_for_gc(uptr begin, size_t size, void (*after_gc)(uptr, size_t));

#endif
