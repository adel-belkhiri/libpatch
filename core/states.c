/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/state.c - patch_state(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"

__public
patch_status patch_states(patch_t patch_h,
			  enum patch_state *current_state,
			  enum patch_state *next_state,
			  enum patch_state *last_state)
{
	struct patch_struct *patch;

	API_ENTRY(api_ret);

	ENSURE_PATCH_HANDLE(patch_h,
			    patch,
			    api_ret,
			    not_a_patch);

	if (!current_state && !next_state && !last_state) {
		api_ret = push_error(PATCH_NOP,
				     "CURRENT_STATE, NEXT_STATE and LAST_STATE are NULL",
				     NULL);
		goto nop;
	}

	api_ret = PATCH_OK;

	if (current_state) {
		*current_state = patch->current_state;
	}

	if (next_state) {
		*next_state = patch->next_state;
	}

	if (last_state) {
		*last_state = patch->last_state;
	}

not_a_patch:
nop:
	API_EXIT(api_ret);
}
