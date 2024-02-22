/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_OLX_H
#define LIBPATCH_CORE_OLX_H

#include <stdio.h>

#include <libpatch/patch.h>

extern patch_status init_olx(void);
extern void fini_olx(void);

extern void diet_olx(void);

extern void *make_olx_buffer(size_t *size, size_t alignment, void *state);
extern void drop_olx_buffer(void *olx, size_t size);

extern void dump_olx(FILE *fp);

#endif
