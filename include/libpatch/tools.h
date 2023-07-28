/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_TOOLS_H
#define LIBPATCH_TOOLS_H

enum patch_iterate {
	PATCH_ITERATE_STOP,
	PATCH_ITERATE_CONTINUE,
};

/* Utilities. */
extern patch_status patch_resolve(const char *module, const char *function,
				  uintptr_t *function_address,
				  size_t *function_size);

extern patch_status patch_module_iterate(const char *module,
					 void *state,
					 void (*module_info)(void *, const char*,
							     uintptr_t, uintptr_t),
					 enum patch_iterate
					 (*iterator)(void *state,
						     const char *,
						     uintptr_t,
						     uintptr_t));

#endif /* LIBPATCH_TOOLS_H */
