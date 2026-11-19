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

typedef struct Dwfl Dwfl;

extern Dwfl *dwfl_handle;

struct dw_module {
	void                   *dwfl_mod;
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

extern patch_status dwarf_register_function(const char *name, uptr address, size_t size);
extern patch_status init_dwarf(void);
extern void fini_dwarf(void);

extern bool dwarf_resolve(uptr addr,
			  uptr *func_ddr, size_t *func_size,
			  char **func_mod, char **func_sym);

extern bool dwarf_modules_reported(void);

extern bool dwarf_resolve_symbol(const char *module, const char *symbol,
				 uptr *func_addr, size_t *func_size);

extern struct dw_module *dwarf_find_module(const char *module);

extern bool dwarf_module_at(uptr addr, struct dw_module **mod);

extern void dump_dwarf(FILE *fp);

extern void dwarf_cfa_offsets(const uptr *addresses,
			      s64 *offsets,
			      bool *defined,
			      size_t count);

#endif
