/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/address.c - patch_address(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"

__public
patch_status patch_address(patch_t patch_h, uptr *address)
{
	API_ENTRY(api_ret);

	struct patch_struct *patch;

	if (NULL == address) {
		api_ret = PATCH_NOP;
		goto nop;
	}

	ENSURE_PATCH_HANDLE(patch_h,
			    patch,
			    api_ret,
			    not_a_patch);

	*address = patch_origin(patch);
	api_ret  = PATCH_OK;

not_a_patch:
nop:
	API_EXIT(api_ret);
}
