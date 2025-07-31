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
 * Instruction.
 *
 * Although we are using Capstone behind the scene, the cs_insn data structure
 * are very-very heavyweight in term of memory, especially on x86.  Thus, we
 * keep only the minimal information in this struct.
 */
struct insn {
	u64          address;
	u16          size;
	u8           bytes[24];
};

/*
 * Disassembled function.
 */
struct dfunc {
	u64                   ref_cnt;
	struct cds_hlist_node hnode;
	const char           *module;
	const char           *sym;
	struct insn          *insns;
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

extern patch_status init_disasm(void);
extern void fini_disasm(void);

extern patch_status disasm_func(const char *mod_sym, const char *func_sym,
				ulong func_addr, size_t func_size,
				struct dfunc **pdfunc);

extern void flush_disasm_cache(void);

extern void dump_disasm(FILE *fp);

extern bool disasm_is_branch_instruction(const u8 *bytes, size_t size);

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

extern cs_insn *make_cs_insn(void);
extern void drop_cs_insn(cs_insn *insn);

extern void struct_to_cs_insn(struct insn *insn, cs_insn *cs_insn);

/* Arch specific. */
extern void make_dfunc_arch(struct dfunc *dfunc, struct dfunc_arch *dfunca,
			    cs_insn *insns, size_t insns_cnt);
extern void drop_dfunc_arch(struct dfunc_arch *dfunca);

extern cs_insn *disasm_one_insn(const u8 *bytes, size_t size, uptr addr);

static inline void disasm_drop_one_insn(cs_insn *insn)
{
	if (insn) {
		cast(void, cs_free(insn, 1));
	}
}

#endif
