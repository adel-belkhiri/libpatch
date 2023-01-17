/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_OLX_H
#define LIBPATCH_CORE_OLX_H

#include "libpatch/patch.h"

extern patch_err init_olx(void);
extern void fini_olx(void);

extern void diet_olx(void);

extern void *make_olx_buffer(size_t *size);
extern void drop_olx_buffer(void *olx, size_t size);

#endif
