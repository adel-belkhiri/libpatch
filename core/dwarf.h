/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_DWARF_H
#define LIBPATCH_CORE_DWARF_H

#include <stdio.h>

#include <libpatch/patch.h>
#include <libpatch/tools.h>

#include "arch/dwarf.h"
#include "utils/list.h"

struct dw_module {
	char                   *name;
	uptr                    begin;
	uptr                    end;
	size_t                  functions_stat;
	struct dw_module_arch   arch;
	struct cds_list_head    node;
	struct dw_function    **functions;
	struct cds_hlist_head   reverse_buckets[];
};

struct dw_function {
	uptr                  addr;
	size_t                size;
	char                 *sym;
	struct cds_hlist_node reverse_hnode;
};

extern patch_status init_dwarf(void);
extern void fini_dwarf(void);

extern bool dwarf_resolve(uptr addr,
			  uptr *func_ddr, size_t *func_size,
			  char **func_mod, char **func_sym);

extern bool dwarf_resolve_symbol(const char *module, const char *symbol,
				 uptr *func_addr, size_t *func_size);

extern bool dwarf_module_at(uptr addr, struct dw_module **mod);

extern void dump_dwarf(FILE *fp);

extern bool dwarf_module_iterate(const char *module,
				 void *state,
				 void (*module_info)(void *, const char*,
						     uptr, uptr),
				 enum patch_iterate
				 (*iterator)(void *,
					     const char *,
					     uintptr_t,
					     uintptr_t));

#endif
