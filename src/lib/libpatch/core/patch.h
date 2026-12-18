/*

 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_CORE_PATCH_H
#define LIBPATCH_CORE_PATCH_H

#include <stdio.h>

#include <libpatch/patch.h>

#include "arch/const.h"
#include "arch/patch.h"
#include "core/attr.h"
#include "core/disasm.h"
#include "core/global.h"
#include "core/wxe.h"
#include "utils/list.h"

/*
 * Reference to a patch in the `patches_addresses_lookup' table.
 */
struct patch_struct_ref {
	struct cds_hlist_node async_node;
	struct patch_struct  *patch;
};

struct patch_overlap_child {
	bool used;
	struct patch_exec_model exec_model;
	bool gpr_only;
	enum patch_abi abi;
};

/*
 * Immutable snapshot of a patch's OLX mapping state.
 *
 * Concurrent fault-handler readers (the SIGTRAP forward map and the
 * patch_olx_original_pc() reverse map) need a consistent view of the OLX
 * buffer address and per-instruction offsets.  Since the patch manager mutates
 * patch->olx_addr / arch.olx_offsets in place when rebuilding an OLX region for
 * an overlap, readers instead consume one of these snapshots, published
 * atomically and retired through RCU.  A snapshot is never mutated after
 * publication; a rebuild publishes a new one and retires the old.
 */
struct patch_olx_snapshot {
	struct cds_hlist_node node;
	uptr   olx_addr;
	size_t olx_size;
	size_t region_insns_cnt;
	u16    olx_offsets[ARCH_MAX_REGION_INSN];
	/*
	 * Per-instruction OLX *entry* offset for the SIGTRAP forward map.  Differs
	 * from olx_offsets[k] only when instruction k carries an overlap child, in
	 * which case it points at the child's pre-handler rather than the bare
	 * relocated instruction (so a thread redirected here runs the untaint/probe
	 * before the instruction executes).
	 */
	u16    entry_offsets[ARCH_MAX_REGION_INSN];
	uptr   region_addrs[ARCH_MAX_REGION_INSN];
};

struct patch_deferred_reclaim;
struct pflow;

struct patch_struct {

	/*
	 * Node in global hashmap of all patches.  This node is used for
	 * lookup of patch handle.
	 *
	 * Lookup of this node is made using the `id' member.  See
	 * `patch_hash_index()'.
	 */
	struct cds_hlist_node main_node;

	/*
	 * Node for pending operation such as disabling and enabling.  If empty,
	 * then no pending operation.
	 */
	struct cds_list_head pending_node;

	/*
	 * References to the patch that are going to be put in the
	 * `patches_addresses_lookup' table for lookup in `find_patch()'.
	 */
	struct patch_struct_ref references[ARCH_MAX_REGION_INSN];

	/*
	 * Unique ID (handle).
	 */
	u64 id;

	/*
	 * Typically used when making the patches.  We do however need to keep a
	 * reference to it, otherwise we would disassemble a function that has a
	 * patch instead of the orginal bytes.
	 */
	struct dfunc *dfunc;

	/*
	 * Instruction offset in dfunc.
	 */
	size_t dfunc_insn_offset;

	/*
	 * Our OLX buffer.  The address is the executable portion of it.
	 */
	uptr   olx_addr;
	size_t olx_size;

	/*
	 * Currently-published OLX mapping snapshot for concurrent readers.
	 * Updated with release semantics whenever olx_addr/olx_offsets change.
	 */
	struct patch_olx_snapshot *olx_snapshot;

	/*
	 * User data referenced by probe descriptors can outlive the patch struct
	 * because retired OLX buffers are reclaimed lazily.  This object is
	 * reference-counted by every retired OLX pflow and frees user data only
	 * after the patch is dropped and all referencing pflows have drained.
	 */
	struct patch_deferred_reclaim *deferred_reclaim;

	/*
	 * Our addresses.
	 */
	struct wxe_addr addr;

	/*
	 * Our trampoline addresses.
	 */
	struct wxe_addr trampoline;

	/*
	 * Copy of the execution model asked by the user.
	 */
	struct patch_exec_model exec_model;
	bool gpr_only;

	/*
	 * ABI to use on the execution model.
	 */
	enum patch_abi abi;

	/*
	 * Current, next and last states of the patch.
	 */
	enum patch_state current_state:1;
	enum patch_state next_state:1;
	enum patch_state last_state:1;

	/*
	 * Number of instruction.
	 */
	u8 region_insns_cnt;

	/*
	 * Child probes for instructions relocated into this patch's OLX region.
	 * Index 0 is the patch head and is intentionally unused for overlaps.
	 */
	struct patch_overlap_child overlap_children[ARCH_MAX_REGION_INSN];

	/*
	 * Architecture dependant states.
	 */
	struct patch_struct_arch arch;
};

static inline struct insn *patch_insns(const struct patch_struct *patch)
{
	assert(patch);
	assert(patch->dfunc);
	return &patch->dfunc->insns[patch->dfunc_insn_offset];
}

static inline struct insn *patch_insn(const struct patch_struct *patch, size_t i)
{
	assert(patch);
	assert(patch->dfunc);
	assert(i < patch->dfunc->insns_cnt - patch->dfunc_insn_offset);
	return &patch_insns(patch)[i];
}

static inline u8 patch_insn_size(const struct patch_struct *patch, size_t i)
{
	assert(i < patch->region_insns_cnt);
	return patch_insn(patch, i)->size;
}

static inline u8 *patch_insn_bytes(const struct patch_struct *patch, size_t k)
{
	return patch_insn(patch, k)->bytes;
}

static inline uptr patch_head(const struct patch_struct *patch)
{
	return cast(uptr, patch->addr.wr);
}

static inline uptr patch_origin(const struct patch_struct *patch)
{
	return cast(uptr, patch->addr.ex);
}

static inline size_t patch_size(const struct patch_struct *patch)
{
	size_t size = 0;
	for (size_t i=0; i<patch->region_insns_cnt; ++i){
		size += patch_insn_size(patch, i);
	}
	return size;
}

static inline uptr patch_insn_addr(const struct patch_struct *patch, size_t k)
{
	assert(patch);
	assert(k < patch->region_insns_cnt);
	return patch_insn(patch, k)->address;
}

static inline uptr patch_end(const struct patch_struct *patch)
{
	return patch_origin(patch) + patch_size(patch);
}


extern patch_status make_patch(size_t dfunc_insn_offset,
			       struct dfunc *dfunc,
			       const struct patch_exec_model *exec_model,
			       const struct patch_attr *attr, bool gpr_only,
			       struct patch_struct **ppatch);

extern patch_status patch_rebuild_olx_for_overlap(struct patch_struct *patch);
extern patch_status patch_check_overlap_supported(struct patch_struct *patch,
						  size_t region_idx,
						  const struct patch_exec_model *exec_model);

extern void drop_patch(struct patch_struct *patch);
extern void drop_all_patches(void);

extern struct patch_struct *handle_to_patch(patch_t patch_h);

extern void enable_patch(struct patch_struct *patch);
extern void disable_patch(struct patch_struct *patch);

extern void enable_all_patches(void);
extern void disable_all_patches(void);

static inline size_t patch_id_hash_index(const struct patch_struct *patch)
{
	assert_pow2(hash_table_bucket_count);

	return patch->id & (hash_table_bucket_count - 1);
}

static inline size_t patch_address_hash_index(const struct patch_struct *patch, size_t k)
{
	assert_pow2(hash_table_bucket_count);
	assert(k < patch->region_insns_cnt);

	return patch_insn(patch, k)->address & (hash_table_bucket_count - 1);
}

static inline bool patch_cfa_defined(const struct patch_struct *patch)
{
	return patch->dfunc->cfa_defined[patch->dfunc_insn_offset];
}

static inline s64 patch_cfa_offset(const struct patch_struct *patch)
{
	return patch->dfunc->cfa_offsets[patch->dfunc_insn_offset];
}

static inline s64 patch_ret_offset(const struct patch_struct *patch)
{
	s64 bias;

	switch (patch->abi) {
	case PATCH_ABI_SYSV:
		bias = -8;
		break;
	}

	return patch_cfa_offset(patch) + bias;
}

/*
 * Global RCU list of published OLX mapping snapshots.  The reverse map
 * (patch_olx_original_pc) walks this under an RCU read lock.
 *
 * Mutation is single-writer.  Both writers -- publish_olx_snapshot()
 * (cds_hlist_add_head_rcu, from make_patch/rebuild) and reclaim_olx_snapshot()
 * (cds_hlist_del_rcu, from the patch_gc reclaim path) -- run under API entry
 * points, and API_ENTRY (core/api.h) takes no lock: libpatch relies on the
 * caller serializing all API calls.  This list inherits that contract.  A
 * caller that runs patch_gc() concurrently with make_patch()/an overlap rebuild
 * would race two RCU writers and corrupt the list.  Readers are RCU-protected
 * and need no such serialization.
 */
extern struct cds_hlist_head olx_snapshots;

/*
 * [olx_hull_lo, olx_hull_hi) covers every OLX buffer ever published to
 * `olx_snapshots.  publish_olx_snapshot() widens it before linking a snapshot
 * and it never shrinks, so a PC outside it is in no OLX buffer: lookups reject
 * it without walking the list.  Empty (lo > hi) until the first publication.
 */
extern uptr olx_hull_lo;
extern uptr olx_hull_hi;

/*
 * Publish a fresh snapshot of `patch's current OLX mapping state and install
 * it atomically as patch->olx_snapshot.  Called by the patch manager.
 */
extern void publish_olx_snapshot(struct patch_struct *patch);

/*
 * pflow annotate reclaim callback: unlink a retired snapshot from
 * `olx_snapshots, wait for a grace period, then free it.
 */
extern void reclaim_olx_snapshot(void *data);

/*
 * Attach the current patch lifetime and an optional OLX snapshot to PFLOW's
 * single reclaim callback slot.
 */
extern void annotate_patch_olx_pflow(struct pflow *pflow,
				     struct patch_struct *patch,
				     struct patch_olx_snapshot *snap);

/*
 * Readers must hold a RCU lock.
 */
extern struct patch_struct *find_patch(uptr at);

extern void dump_patch(FILE *fp);

#endif
