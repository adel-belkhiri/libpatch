/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * enable.c - patch_enable(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/patch.h"

cattr_public
patch_status patch_enable(patch_t handle)
{
	API_ENTRY(api_ret);
	struct patch_struct *patch;

	ENSURE_PATCH_HANDLE(handle, patch, api_ret, bad_ref);

	if (PATCH_ENABLED == patch->next_state) {
		api_ret = push_error(PATCH_NOP,
				     "patch already enabled",
				     "#:handle %" PRIu64,
				     handle);
	} else {
		api_ret = PATCH_OK;
	}

	enable_patch(patch);
bad_ref:
	API_EXIT(api_ret);
}

cattr_public
patch_status patch_enable_all(void)
{
	API_ENTRY(api_ret);
	api_ret = PATCH_OK;
	enable_all_patches();
	API_EXIT(api_ret);
}
