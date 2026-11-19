/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * resolve.c - patch_resolve(3) implementation.
 */

#include <libpatch/patch.h>
#include <libpatch/tools.h>

#include "core/api.h"
#include "core/dwarf.h"
#include "core/global.h"

cattr_public
patch_status patch_resolve(const char *module, const char *function,
			   uintptr_t *function_address,
			   size_t *function_size)
{
	API_ENTRY(api_ret);
	uptr func_addr;
	size_t func_size;

	if ((NULL == function_address) &&
	    (NULL == function_size)) {
		api_ret = push_error(PATCH_NOP,
				     "FUNCTION_ADDRESS and FUNCTION_SIZE are NULL",
				     NULL);
		goto out;
	}

	if (dwarf_resolve_symbol(module, function, &func_addr, &func_size)) {
		if (function_address) {
			*function_address = func_addr;
		}
		if (function_size) {
			*function_size = func_size;
		}
		api_ret = PATCH_OK;
	} else {
		api_ret = push_error(PATCH_ERR_LOCATION,
				     "could not resolve symbolic location",
				     "#:module %s #:function %s",
				     module, function);
	}
out:
	API_EXIT(api_ret);
}

cattr_public
patch_status patch_register_function(const char *name, uintptr_t address, size_t size)
{
	API_ENTRY(api_ret);
	api_ret = dwarf_register_function(name, address, size);
	API_EXIT(api_ret);
}
