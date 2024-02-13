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

static inline struct insn *patch_insn(const struct patch_struct *patch,
				      size_t i)
{
	assert(patch);
	assert(patch->dfunc);
	assert(i < patch->dfunc->insns_cnt - patch->dfunc_insn_offset);
	return &patch_insns(patch)[i];
}

static inline u8 patch_insn_size(const struct patch_struct *patch,
				 size_t i)
{
	assert(i < patch->region_insns_cnt);
	return patch_insn(patch, i)->size;
}

static inline u8 *patch_insn_bytes(const struct patch_struct *patch,
					    size_t k)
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
			       enum patch_abi abi,
			       bool enable,
			       u64 flags,
			       struct patch_struct **ppatch);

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
 * Readers must hold a RCU lock.
 */
extern struct patch_struct *find_patch(uptr at);

extern void dump_patch(FILE *fp);

#endif
