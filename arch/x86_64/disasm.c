/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <capstone.h>

#include "core/disasm.h"
#include "utils/buf.h"

static size_t *annotate_bb(size_t *bb_entries, const struct dfunc *dfunc, uptr addr)
{
	for (size_t i=0; i<dfunc->insns_cnt; ++i) {
		if (dfunc->insns[i].address != addr) {
			continue;
		}

		for (size_t b=0; b<buf_cnt(bb_entries); ++b) {
			if (bb_entries[b] == i) {
				goto end;
			}
		}

		buf_push(bb_entries, &i);

		break;
	}
end:
	return bb_entries;
}

void make_dfunc_arch(struct dfunc* dfunc, struct dfunc_arch *dfunca)
{
	size_t *bb_entries;
	size_t zero = 0;

	/*
	 * First instruction of function is always the entry of a basic
	 * block.
	 */
	buf_new(bb_entries);
	buf_push(bb_entries, &zero);

	dfunca->is_leaf           = 1;
	dfunca->has_indirect_jump = 0;
	dfunca->has_ret           = 0;

	for (size_t i=0; i<dfunc->insns_cnt; ++i) {

		cs_x86    *x86;
		cs_detail *detail;
		cs_insn   *insn;

		insn   = &dfunc->insns[i];
		detail = insn->detail;

		assert(detail);

		x86 = &detail->x86;

		for (size_t gi=0; gi<detail->groups_count; ++gi) {
			switch (detail->groups[gi]) {
			case CS_GRP_CALL:
				dfunca->is_leaf = 0;
				bb_entries = annotate_bb(bb_entries, dfunc,
							 insn->address + insn->size);
				break;
			case CS_GRP_JUMP:
				for (size_t oi=0; oi<x86->op_count; ++oi) {
					if (X86_OP_IMM != x86->operands[oi].type) {
						dfunca->has_indirect_jump = 1;
						break;
					}
				}
				break;
			case CS_GRP_BRANCH_RELATIVE:
				/* NOTE: Capstone calculate the target for us. */
				assert(1 == x86->op_count);
				assert(X86_OP_IMM == x86->operands[0].type);
				bb_entries = annotate_bb(bb_entries,
							 dfunc,
							 x86->operands[0].imm);
				bb_entries = annotate_bb(bb_entries, dfunc,
							 insn->address +
							 insn->size);
				break;
			case CS_GRP_RET:
				dfunca->has_ret = 1;
				break;
			}
		}
	}

	dfunca->bb_entries_cnt = buf_cnt(bb_entries);
	dfunca->bb_entries     = buf_fit(bb_entries);
}

void drop_dfunc_arch(struct dfunc_arch *dfunca)
{
	if (dfunca->bb_entries_cnt) {
		buf_del(dfunca->bb_entries);
	}
}

patch_err found_fentry_arch(const struct dfunc *dfunc, size_t *insn_offset)
{
	u8 endbr64[] = { 0xf3, 0x0f, 0x1e, 0xfa };

	if (!dfunc->arch.has_ret) {
		goto fail;
	}

	for (size_t i=0; i<dfunc->insns_cnt; ++i) {

		if (dfunc->insns[i].size != sizeof(endbr64) ||
		    0 != memcmp(dfunc->insns[i].bytes, endbr64, sizeof(endbr64))) {
			*insn_offset = i;
			return PATCH_OK;
		}
	}
fail:
	return PATCH_EFAIL;
}
