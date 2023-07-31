/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <capstone.h>

#include "core/disasm.h"
#include "utils/buf.h"

static uptr *annotate_bb(uptr *bb_entries, uptr addr)
{
	buf_push(bb_entries, &addr);

	return bb_entries;
}

static uptr *uniq_bb_entries(uptr *bb_entries)
{
	size_t wr;

	wr = 1;
	for (size_t rd=1; rd<buf_cnt(bb_entries); ++rd) {
		if (bb_entries[rd] == bb_entries[rd - 1]) {
			continue;
		}
		bb_entries[wr++] = bb_entries[rd];
	}

	buf_truncate(bb_entries, wr);
	buf_fit(bb_entries);

	return bb_entries;
}

static int cmp_bb_entries(const void *A, const void *B)
{
	const uptr *a, *b;

	a = A;
	b = B;

	if (a < b) {
		return -1;
	}

	if (a > b) {
		return 1;
	}

	return 0;
}

void make_dfunc_arch(struct dfunc* dfunc, struct dfunc_arch *dfunca)
{
	uptr *bb_entries;
	size_t zero = 0;

	/*
	 * First instruction of function is always the entry of a basic
	 * block.
	 */
	buf_new(bb_entries);
	buf_push(bb_entries, &zero);

	dfunca->has_indirect_jump     = 0;
	dfunca->touch_extended_states = 0;

	for (size_t i=0; i<dfunc->insns_cnt; ++i) {

		cs_x86    *x86;
		cs_detail *detail;
		cs_insn   *insn;
		u8 endbr64[] = { 0xf3, 0x0f, 0x1e, 0xfa };

		insn   = &dfunc->insns[i];
		detail = insn->detail;

		assert(detail);

		x86 = &detail->x86;

		/*
		 * endbr64 is for indirect jump.  Assume that it is a basic
		 * block entry.
		 */
		if (insn->size == sizeof(endbr64) &&
		    (0 == memcmp(insn->bytes, endbr64, sizeof(endbr64)))) {
			bb_entries = annotate_bb(bb_entries, insn->address);
		}

		for (size_t gi=0; gi<detail->groups_count; ++gi) {
			switch (detail->groups[gi]) {
			case CS_GRP_CALL:
				bb_entries = annotate_bb(bb_entries,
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
							 x86->operands[0].imm);
				bb_entries = annotate_bb(bb_entries,
							 insn->address +
							 insn->size);
				break;
			case X86_GRP_3DNOW:  /* fall through */
			case X86_GRP_AES:    /* fall through */
			case X86_GRP_ADX:    /* fall through */
			case X86_GRP_AVX:    /* fall through */
			case X86_GRP_AVX2:   /* fall through */
			case X86_GRP_AVX512: /* fall through */
			case X86_GRP_F16C:   /* fall through */
			case X86_GRP_FMA:    /* fall through */
			case X86_GRP_FMA4:   /* fall through */
			case X86_GRP_MMX:    /* fall through */
			case X86_GRP_SHA:    /* fall through */
			case X86_GRP_SSE1:   /* fall through */
			case X86_GRP_SSE2:   /* fall through */
			case X86_GRP_SSE3:   /* fall through */
			case X86_GRP_SSE41:  /* fall through */
			case X86_GRP_SSE42:  /* fall through */
			case X86_GRP_SSE4A:  /* fall through */
			case X86_GRP_SSSE3:  /* fall through */
			case X86_GRP_PCLMUL: /* fall through */
			case X86_GRP_XOP:    /* fall through */
			case X86_GRP_CDI:    /* fall through */
			case X86_GRP_ERI:    /* fall through */
			case X86_GRP_TBM:    /* fall through */
			case X86_GRP_DQI:    /* fall through */
			case X86_GRP_BWI:    /* fall through */
			case X86_GRP_PFI:    /* fall through */
			case X86_GRP_VLX:    /* fall through */
			case X86_GRP_NOVLX:  /* fall through */
			case X86_GRP_FPU:
				dfunca->touch_extended_states = 1;
				break;
			}
		}
	}

	qsort(bb_entries,
	      buf_cnt(bb_entries),
	      sizeof(uptr),
	      cmp_bb_entries);

	bb_entries = uniq_bb_entries(bb_entries);

	dfunca->bb_entries_cnt = buf_cnt(bb_entries);
	dfunca->bb_entries     = buf_fit(bb_entries);
}

void drop_dfunc_arch(struct dfunc_arch *dfunca)
{
	if (dfunca->bb_entries_cnt) {
		buf_del(dfunca->bb_entries);
	}
}

bool arch_dfunc_has_indirect_jump(struct dfunc *dfunc)
{
	return dfunc->arch.has_indirect_jump;
}
