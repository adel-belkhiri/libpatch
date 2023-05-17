/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_CONST_H
#define LIBPATCH_CORE_CONST_H

#include <stdio.h>

#include <libpatch/patch.h>

#include "arch/const.h"

extern size_t system_page_size;
extern size_t instruction_cache_line_size;
extern size_t data_cache_line_size;
extern size_t instruction_cache_line_per_page;
extern size_t data_cache_line_per_page;

extern patch_status init_const(void);

/* Architecture specific. */
extern bool get_cache_line_sizes_arch(size_t *data, size_t *insn);

extern void dump_const(FILE *fp);


#endif
