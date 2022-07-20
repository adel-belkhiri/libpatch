/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_DWARF_H
#define LIBPATCH_CORE_DWARF_H

#include "libpatch/patch.h"

extern patch_err init_dwarf(char **debuginfo_path, const char *filter_module);
extern patch_err fini_dwarf(void);
extern patch_err dwarf_acquire_hole(uptr target, size_t require_size, uptr *begin, size_t *size);
extern patch_err dwarf_release_hole(uptr begin, size_t size);
extern patch_err dwarf_addr_info(uptr addr, uptr *faddr, size_t *fsize, const char **fsym);
extern patch_err dwarf_sym_info(const char *sym, uptr *faddr, size_t *fsize);

#endif
