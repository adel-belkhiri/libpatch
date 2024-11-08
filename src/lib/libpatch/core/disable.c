/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * disable.c - patch_disable(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/patch.h"

cattr_public
patch_status patch_disable(patch_t handle)
{
	API_ENTRY(api_ret);
	struct patch_struct *patch;

	ENSURE_PATCH_HANDLE(handle, patch, api_ret, bad_ref);

	if (PATCH_DISABLED == patch->next_state) {
		api_ret = push_error(PATCH_NOP,
				     "patch already disabled",
				     "#:handle %" PRIu64,
				     handle);
	} else {
		api_ret = PATCH_OK;
	}

	disable_patch(patch);
bad_ref:
	API_EXIT(api_ret);
}

cattr_public
patch_status patch_disable_all(void)
{
	API_ENTRY(api_ret);
	api_ret = PATCH_OK;
	disable_all_patches();
	API_EXIT(api_ret);
}
