/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_CONST_H
#define LIBPATCH_CORE_CONST_H

#include "libpatch/patch.h"

extern size_t system_page_size;
extern size_t cache_l1_size;
extern size_t cache_line_per_page;

extern patch_err init_const(void);

#endif
