/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_DISASM_H
#define LIBPATCH_CORE_DISASM_H

#include <capstone.h>

#include "libpatch/patch.h"

#include "arch-disasm.h"
#include "utils/list.h"

/*
 * Disassembled function.
 */
struct dfunc {
	u64                   ref_cnt;
	struct cds_hlist_node hnode;
	char                 *sym;
	cs_insn              *insns;
	size_t                insns_cnt;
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

extern patch_err disasm_at(u64 flags, uptr addr, size_t *insn_offset, struct dfunc **pdfunc);
extern patch_err disasm_at2(u64 flags, const char *fsym, size_t *insn_offset, struct dfunc **pdfunc);
extern patch_err init_disasm(void);
extern patch_err fini_disasm(void);

extern void flush_disasm_cache(void);

extern patch_err regs_access(const cs_insn *insn, cs_regs regs_read, u8 *read_count, cs_regs regs_write, u8 *write_count);

/* Arch specific. */
extern void make_dfunc_arch(struct dfunc *dfunc, struct dfunc_arch *dfunca);
extern void drop_dfunc_arch(struct dfunc_arch *dfunca);
extern patch_err found_fentry_arch(const struct dfunc *dfunc, size_t *insn_offset);

static inline uptr dfunc_origin(const struct dfunc *dfunc)
{
	return dfunc->insns[0].address;
}

#endif
