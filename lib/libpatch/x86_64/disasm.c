/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <capstone.h>

#include "core/disasm.h"
#include "core/last-error.h"
#include "utils/buf.h"

void make_dfunc_arch(struct dfunc* dfunc, struct dfunc_arch *dfunca,
		     cs_insn *insns, size_t insns_cnt)
{
	dfunca->touch_extended_states = 0;

	for (size_t i=0; i<insns_cnt; ++i) {

		cs_detail *detail;
		cs_insn   *insn;

		insn   = &insns[i];
		detail = insn->detail;

		assert(detail);

		for (size_t gi=0; gi<detail->groups_count; ++gi) {
			switch (detail->groups[gi]) {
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
}

void drop_dfunc_arch(struct dfunc_arch *dfunca)
{

}

patch_status arch_get_divert_candidate(const struct dfunc *dfunc, size_t *candidates)
{
	u8 endbr64[] = {
		0xf3, 0x0f, 0x1e, 0xfa,
	};

	struct insn *insn = &dfunc->insns[0];

	if (sizeof(endbr64) == insn->size ||
	    (0 == memcmp(insn->bytes, endbr64, sizeof(endbr64)))) {
		if (dfunc->insns_cnt == 1) {
			return push_error(PATCH_ERR_FAIL,
					  "trying to divert function with single endb64",
					  "#:function %p",
					  cast(void*, insn->address));
		}
		size_t one = 1;
		buf_push(candidates, &one);
		return PATCH_OK;
	} else {
		size_t zero = 0;
		buf_push(candidates, &zero);
		return PATCH_OK;
	}

	return push_error(PATCH_ERR_FAIL,
			  "could not find divertion point of function",
			  "#:function %p",
			  cast(void*, insn->address));
}
