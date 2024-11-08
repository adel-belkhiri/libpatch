/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * configure.c - patch_configure(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/dwarf.h"
#include "core/last-error.h"
#include "utils/buf.h"

cattr_public
patch_status patch_configure(const struct patch_option *option)
{
	API_ENTRY(api_ret);
	char *new_path;

	api_ret = PATCH_OK;

	ENSURE_NOT_NULL(option, api_ret, PATCH_ERR_INVAL, null_option);

	switch (option->type) {
	case PATCH_OPT_PANIC_HOOK:
		panic_hook = option->panic_hook;
		break;
	case PATCH_OPT_DEBUG_PATH:
		if (option->debug_path) {
			new_path = strdup(option->debug_path);
			buf_push(debuginfo_paths, &new_path);
		}
		break;
	default:
		api_ret = push_error(PATCH_ERR_NOT_SUP, NULL, NULL);
		break;
	}

null_option:
	API_EXIT(api_ret);
}
