/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/canon.c - patch_canon(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"

__public
patch_status patch_canon(patch_t patch_h,
			 struct patch_canonical_location *canon)
{
	struct patch_struct *patch;

	API_ENTRY(api_ret);

	if (NULL == canon) {
		api_ret = push_error(PATCH_NOP,
				     "CANON is NULL",
				     NULL);
		goto nop;
	}

	ENSURE_PATCH_HANDLE(patch_h,
			    patch,
			    api_ret,
			    not_a_patch);

	canon->module   = patch->dfunc->module;
	canon->function = patch->dfunc->sym;

	for (size_t k=0; k<patch->dfunc->insns_cnt; ++k) {
		if (patch->dfunc->insns[k].address == patch_origin(patch)) {
			canon->instruction_offset  = k;
			api_ret                    = PATCH_OK;
			break;
		}
	}

not_a_patch:
nop:
	API_EXIT(api_ret);
}
