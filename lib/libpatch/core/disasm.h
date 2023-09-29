/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_DISASM_H
#define LIBPATCH_CORE_DISASM_H

#include <stdio.h>

#include <capstone.h>

#include <libpatch/patch.h>

#include "arch/disasm.h"
#include "utils/list.h"

/*
 * Disassembled function.
 */
struct dfunc {
	u64                   ref_cnt;
	struct cds_hlist_node hnode;
	const char           *module;
	const char           *sym;
	cs_insn              *insns;
	s64                  *cfa_offsets;
	bool                 *cfa_defined;
	union {
		size_t insns_cnt;
		size_t insns_count;
	};
	uptr                  addr;
	u64                   size;
	struct dfunc_arch     arch;
};

static inline void acquire_dfunc(struct dfunc *dfunc)
{
	++dfunc->ref_cnt;
}

static inline void release_dfunc(struct dfunc *dfunc)
{
	assert(dfunc->ref_cnt > 0);
	--dfunc->ref_cnt;
}

extern patch_status init_disasm(void);
extern void fini_disasm(void);

extern patch_status disasm_func(const char *mod_sym, const char *func_sym,
				ulong func_addr, size_t func_size,
				struct dfunc **pdfunc);

extern void flush_disasm_cache(void);

extern patch_status regs_access(const cs_insn *insn,
				cs_regs regs_read, u8 *read_count,
				cs_regs regs_write, u8 *write_count);

extern void dump_disasm(FILE *fp);

static inline struct dfunc *dfunc_up_ref(struct dfunc *dfunc)
{
	++dfunc->ref_cnt;
	return dfunc;
}

static inline void dfunc_down_ref(struct dfunc *dfunc)
{
	assert(dfunc->ref_cnt > 0);
	--dfunc->ref_cnt;
}

extern struct dfunc *lookup_dfunc(uptr addr);

/* Arch specific. */
extern void make_dfunc_arch(struct dfunc *dfunc, struct dfunc_arch *dfunca);
extern void drop_dfunc_arch(struct dfunc_arch *dfunca);

#endif
