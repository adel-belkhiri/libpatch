/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * address.c - patch_address(3) implementation.
 */

#include <libpatch/patch.h>

#include <urcu/urcu-bp.h>

#include "core/api.h"

cattr_public
patch_status patch_address(patch_t patch_h, uptr *address)
{
	API_ENTRY(api_ret);

	struct patch_struct *patch;

	if (NULL == address) {
		api_ret = PATCH_NOP;
		goto nop;
	}

	ENSURE_PATCH_HANDLE(patch_h,
			    patch,
			    api_ret,
			    not_a_patch);

	*address = patch_origin(patch);
	api_ret  = PATCH_OK;

not_a_patch:
nop:
	API_EXIT(api_ret);
}

cattr_public
patch_status patch_olx(patch_t patch_h, uptr *address, size_t *size)
{
	API_ENTRY(api_ret);

	struct patch_struct *patch;

	if (NULL == address && NULL == size) {
		api_ret = PATCH_NOP;
		goto nop;
	}

	ENSURE_PATCH_HANDLE(patch_h,
			    patch,
			    api_ret,
			    not_a_patch);

	rcu_read_lock_bp();
	{
		struct patch_olx_snapshot *snap;
		uptr olx_addr = 0;
		size_t olx_size = 0;

		snap = __atomic_load_n(&patch->olx_snapshot, __ATOMIC_ACQUIRE);
		if (snap) {
			olx_addr = snap->olx_addr;
			olx_size = snap->olx_size;
		}

		if (address)
			*address = olx_addr;
		if (size)
			*size = olx_size;
	}
	rcu_read_unlock_bp();

	api_ret = PATCH_OK;

not_a_patch:
nop:
	API_EXIT(api_ret);
}

cattr_public
patch_status patch_olx_original_pc(uptr olx_pc, uptr *address)
{
	API_ENTRY(api_ret);

	bool found = false;

	if (NULL == address) {
		api_ret = PATCH_NOP;
		goto nop;
	}

	/*
	 * This runs on application fault-handler threads, concurrently with the
	 * (serialized) patch manager publishing and retiring OLX mapping
	 * snapshots.  Walk the global `olx_snapshots' list under the RCU
	 * read-side lock: publish_olx_snapshot() adds nodes with
	 * cds_hlist_add_head_rcu(), and reclaim_olx_snapshot() (fired from the
	 * GC once no thread executes inside the retired buffer) waits for a
	 * grace period before freeing, so every snapshot we reference here stays
	 * live and maps to a still-mapped OLX buffer.
	 */
	rcu_read_lock_bp();

	{
		struct patch_olx_snapshot *snap;

		cds_hlist_for_each_entry_rcu_2(snap, &olx_snapshots, node) {

			if (snap->olx_addr == 0 || snap->olx_size == 0) {
				continue;
			}
			if (olx_pc < snap->olx_addr ||
			    olx_pc >= snap->olx_addr + snap->olx_size) {
				continue;
			}

			for (size_t k=0; k<snap->region_insns_cnt; ++k) {
				if (olx_pc == snap->olx_addr + snap->olx_offsets[k]) {
					*address = snap->region_addrs[k];
					api_ret = PATCH_OK;
					found = true;
					break;
				}
			}

			if (found) {
				break;
			}
		}
	}

	rcu_read_unlock_bp();

	if (!found) {
		api_ret = push_error(PATCH_ERR_LOCATION,
				     "OLX PC does not map to a relocated instruction",
				     "#:address %p", cast(void*, olx_pc));
	}
nop:
	API_EXIT(api_ret);
}

cattr_public
patch_status patch_olx_origin(uptr olx_pc, uptr *address)
{
	patch_status ret = PATCH_NOP;

	/*
	 * No API_ENTRY: it would drop the previous error (free) and a miss
	 * would record one (malloc).  Allocators call this.
	 */
	if (!__atomic_load_n(&library_initialized, __ATOMIC_RELAXED) ||
	    NULL == address) {
		return PATCH_NOP;
	}

	/*
	 * Reject PCs outside every OLX buffer without entering the read-side
	 * critical section.  The bounds only widen, before the snapshot that
	 * widens them is linked, so this never hides a reachable snapshot.
	 */
	if (olx_pc < __atomic_load_n(&olx_hull_lo, __ATOMIC_ACQUIRE) ||
	    olx_pc >= __atomic_load_n(&olx_hull_hi, __ATOMIC_ACQUIRE)) {
		return PATCH_NOP;
	}

	/*
	 * See patch_olx_original_pc() for the snapshot lifetime, and
	 * include/libpatch/patch.h for the cost of a thread's first read-side
	 * lock.
	 */
	rcu_read_lock_bp();

	{
		struct patch_olx_snapshot *snap;

		cds_hlist_for_each_entry_rcu_2(snap, &olx_snapshots, node) {

			if (snap->olx_addr == 0 || snap->olx_size == 0 ||
			    snap->region_insns_cnt == 0) {
				continue;
			}
			if (olx_pc < snap->olx_addr ||
			    olx_pc >= snap->olx_addr + snap->olx_size) {
				continue;
			}

			size_t k = 0;

			/* Relocated instructions are emitted in order. */
			while (k + 1 < snap->region_insns_cnt &&
			       snap->olx_addr + snap->olx_offsets[k + 1] <= olx_pc) {
				++k;
			}

			*address = snap->region_addrs[k];
			ret = PATCH_OK;
			break;
		}
	}

	rcu_read_unlock_bp();

	return ret;
}

cattr_public
patch_status patch_register_thread(void)
{
	/*
	 * No API_ENTRY, so that it works before patch_init() and keeps the
	 * last error.  Registration is idempotent and liburcu-bp unregisters
	 * the thread when it exits.
	 */
	urcu_bp_register_thread();

	return PATCH_OK;
}
