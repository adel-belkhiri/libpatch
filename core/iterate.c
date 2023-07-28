/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/iterate.c - patch_module_iterate(3) implementation.
 */

#include <libpatch/patch.h>
#include <libpatch/tools.h>

#include "core/api.h"
#include "core/dwarf.h"
#include "core/global.h"

__public
patch_status patch_module_iterate(const char *module,
				  void *state,
				  void (*module_info)(void *, const char*,
						      uptr, uptr),
				  enum patch_iterate
				  (*iterator)(void *,
					      const char *,
					      uintptr_t,
					      uintptr_t))
{
	API_ENTRY(api_ret);

	ENSURE_NOT_NULL(iterator,
			api_ret,
			PATCH_ERR_INVAL,
			null_iterator);

	if (dwarf_module_iterate(module, state, module_info, iterator)) {
		api_ret = PATCH_OK;
	} else {
		api_ret = push_error(PATCH_NOP,
				     "no module matching pattern",
				     "#:pattern %s",
				     module);
	}

null_iterator:
	API_EXIT(api_ret);
}
