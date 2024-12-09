/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * attr.c - Patches attributes routines.
 */

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/attr.h"

#ifdef patch_attr_init
#  undef patch_attr_init
#endif

#define PATCH_ATTR(attr) cast(struct patch_attr *, &(attr)->bytes[0])

struct patch_attr default_attr = {
	.version       = sizeof(struct patch_attr),
	.abi           = PATCH_ABI_OS,
	.trap_policy   = PATCH_TRAP_POLICY_ALLOW,
	.initial_state = PATCH_DISABLED,
};

cattr_public
patch_status patch_attr_init(patch_attr *attr, size_t size)
{
	size_t min_size;

	API_ENTRY(api_ret);

	if (size > sizeof(default_attr)) {
		min_size = sizeof(default_attr);
	} else {
		min_size = size;
	}

	memcpy(PATCH_ATTR(attr), &default_attr, min_size);

	PATCH_ATTR(attr)->version = min_size;

	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}

cattr_public
patch_status patch_attr_fini(patch_attr *attr)
{
	(void) attr;

	API_ENTRY(api_ret);

	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}

cattr_public
patch_status patch_attr_set_abi(patch_attr *attr, enum patch_abi abi)
{
	API_ENTRY(api_ret);

	PATCH_ATTR(attr)->abi = abi;

	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}

cattr_public
patch_status patch_attr_set_trap_policy(patch_attr *attr, enum patch_trap_policy policy)
{
	API_ENTRY(api_ret);

	PATCH_ATTR(attr)->trap_policy = policy;

	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}

cattr_public
patch_status patch_attr_set_initial_state(patch_attr *attr, enum patch_state state)
{
	API_ENTRY(api_ret);

	PATCH_ATTR(attr)->initial_state = state;

	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}
