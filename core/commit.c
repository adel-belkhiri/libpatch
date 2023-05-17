/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/commit.c - patch_commit(3) implementation.
 */

#include <libpatch/patch.h>

#include "arch/const.h"
#include "core/api.h"
#include "core/global.h"
#include "core/patch.h"
#include "utils/list.h"

/* Architecture specifics. */
extern void uninstall_patches_arch(struct cds_list_head *patches);
extern void install_patches_arch(struct cds_list_head *patches);

static void uninstall_patches_drop(struct cds_list_head *list)
{
	struct patch_struct *patch, *tmp;

	/*
	 * Start by uninstalling the patches.  After this, no thread can enter
	 * the patche's flows.
	 */
	uninstall_patches_arch(list);

	/*
	 * Apply states.  This is necessary even if the patches are getting
	 * dropped after!
	 *
	 * To understand why, see pflow reclamation.
	 */
	cds_list_for_each_entry(patch, list, pending_node) {
		patch->current_state = PATCH_DISABLED;
		patch->next_state    = PATCH_DISABLED;
		patch->last_state    = PATCH_ENABLED;

	}

	/*
	 * Drop the patches.
	 */
	cds_list_for_each_entry_safe(patch, tmp, list, pending_node) {
		drop_patch(patch);
	}

	CDS_INIT_LIST_HEAD(list);
}

static void uninstall_patches(struct cds_list_head *list)
{
	struct patch_struct *patch;

	uninstall_patches_arch(list);

	cds_list_for_each_entry(patch, list, pending_node) {
		patch->current_state = PATCH_DISABLED;
		patch->next_state    = PATCH_DISABLED;
		patch->last_state    = PATCH_ENABLED;
	}

	CDS_INIT_LIST_HEAD(list);
}

static void install_patches(struct cds_list_head *list)
{
	struct patch_struct *patch;

	cds_list_for_each_entry(patch, list, pending_node) {
		patch->current_state = PATCH_ENABLED;
		patch->next_state    = PATCH_ENABLED;
		patch->last_state    = PATCH_DISABLED;
	}

	install_patches_arch(list);

	CDS_INIT_LIST_HEAD(list);
}

__public
patch_status patch_commit(void)
{
	API_ENTRY(api_ret);
	api_ret = PATCH_OK;

	/*
	 * 1) Uinstall patches to reclaim and free them.
	 */
	uninstall_patches_drop(&patches_to_reclaim);

	/*
	 * 2) Uninstall patches marked for disabling.
	 */
	uninstall_patches(&patches_to_disable);

	/*
	 * 3) Install patches marked for enabling.
	 */
	install_patches(&patches_to_enable);

	API_EXIT(api_ret);
}
