/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * drop.c - patch_drop(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/patch.h"

cattr_public
patch_status patch_drop(patch_t handle)
{
	API_ENTRY(api_ret);
	struct patch_struct *patch;

	ENSURE_PATCH_HANDLE(handle, patch, api_ret, bad_ref);

	drop_patch(patch);

	api_ret = PATCH_OK;
bad_ref:
	API_EXIT(api_ret);
}

cattr_public
patch_status patch_drop_all(void)
{
	API_ENTRY(api_ret);
	api_ret = PATCH_OK;
	drop_all_patches();
	API_EXIT(api_ret);

}
