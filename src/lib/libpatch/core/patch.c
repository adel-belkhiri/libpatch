/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include <errno.h>
#include <sys/mman.h>

#include <pthread.h>

#include <urcu/urcu-bp.h>

#include "arch/const.h"
#include "core/disasm.h"
#include "core/gc.h"
#include "core/patch.h"
#include "utils/alloc.h"
#include "utils/buf.h"
#include "utils/list.h"

/*
 * Architecture specific.
 */
extern patch_status make_patch_arch(struct patch_struct *patch, const struct patch_attr *attr);
extern struct pflow *drop_patch_arch(struct patch_struct *patch);
extern void dump_patch_struct_arch(const struct patch_struct *patch, FILE *fp);

static u64 patch_id = 0;

patch_status make_patch(size_t dfunc_insn_offset,
			struct dfunc *dfunc,
			const struct patch_exec_model *exec_model,
			const struct patch_attr *attr,
			struct patch_struct **ppatch)
{
	patch_status ret = PATCH_BUG;
	struct patch_struct *patch;

	assert(dfunc_insn_offset < dfunc->insns_cnt);

	/*
	 * Collision!  A patch is already at that address.
	 */
	if (find_patch(dfunc->insns[dfunc_insn_offset].address)) {
		ret = PATCH_ERR_FAIL;
		goto out;
	}

	patch = xmalloc(sizeof(struct patch_struct));

	cds_hlist_init(&patch->main_node);
	CDS_INIT_LIST_HEAD(&patch->pending_node);

	patch->id = patch_id++;

	patch->dfunc             = dfunc_up_ref(dfunc);
	patch->dfunc_insn_offset = dfunc_insn_offset;

	patch->olx_addr = 0;
	patch->olx_size = 0;

	/* Fill patch->addr */
	wxe_addresses_pair(&patch->addr,
			   dfunc->insns[dfunc_insn_offset].address);

	/* Fill patch->trampoline */
	wxe_addresses_init(&patch->trampoline);

	memcpy(&patch->exec_model, exec_model, sizeof(*exec_model));

	patch->abi           = attr->abi;
	patch->current_state = PATCH_DISABLED;
	patch->next_state    = PATCH_DISABLED;
	patch->last_state    = PATCH_DISABLED;

	ret = make_patch_arch(patch, attr);

	if (PATCH_OK != ret) {
	collision:
		dfunc_down_ref(patch->dfunc);
		xfree(patch);
		--patch_id;
		goto out;
	}

	/* Check for collision in patch window. */
	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		/*
		 * Collision in patch window.
		 */
		if (find_patch(patch_insn_addr(patch, k))) {
			ret = PATCH_ERR_FAIL;
			goto collision;
		}
	}

	/* Add to lookup table. */
	for (size_t k=0; k<patch->region_insns_cnt; ++k) {

		struct cds_hlist_node *async_node;
		struct patch_struct_ref *ref;
		struct cds_hlist_head *head;
		size_t head_index;

		ref        = &patch->references[k];
		async_node = &ref->async_node;
		head_index = patch_address_hash_index(patch, k);
		head       = &patches_addresses_lookup[head_index];

		ref->patch = patch;

		assert(!find_patch(patch_insn_addr(patch, k)));

		cds_hlist_init(async_node);
		cds_hlist_add_head_rcu(async_node, head);

		assert(find_patch(patch_insn_addr(patch, k)));
	}

	/* Commit handle. */
	cds_hlist_add_head(&patch->main_node,
			   &all_patches[patch_id_hash_index(patch)]);

	if (PATCH_ENABLED == attr->initial_state) {
		enable_patch(patch);
	}

	*ppatch = patch;
out:
	return ret;
}

static void drop_patch_pflow(struct patch_struct *patch)
{
	struct pflow *pflow;

	pflow = drop_patch_arch(patch);

	if (!pflow) {
		return;
	}

	switch (patch->exec_model.type) {
	case PATCH_EXEC_MODEL_PROBE:             /* fall through */
	case PATCH_EXEC_MODEL_PROBE_AROUND:      /* fall through */
	case PATCH_EXEC_MODEL_PROBE_AROUND_STEP: /* fall through */
	case PATCH_EXEC_MODEL_PROBE_RETURN:	 /* fall through */
		if (patch->exec_model.probe.free_user_data) {
			annotate_pflow(pflow,
				       patch->exec_model.probe.user_data,
				       patch->exec_model.probe.free_user_data);
		}
		break;
	default:
		break;
	}

	gc_mark(pflow);
}

cattr_notnull
void drop_patch(struct patch_struct *patch)
{
	/* Invalidate the handle. */
	if (cds_hlist_linked(&patch->main_node)) {
		cds_hlist_del_and_init(&patch->main_node);
	}

	/* Enqueue for lazy reclamation */
	if (PATCH_ENABLED == patch->current_state)  {
		patch->next_state = PATCH_DISABLED;
		cds_list_del_init(&patch->pending_node);
		cds_list_add(&patch->pending_node,
			     &patches_to_reclaim);
		return;
	} else if (!cds_list_empty(&patch->pending_node)) {
		cds_list_del_init(&patch->pending_node);
	}

	/* Remove from addresses lookup table. */
	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		cds_hlist_del_rcu(&patch->references[k].async_node);
	}
	synchronize_rcu_bp();

	drop_patch_pflow(patch);

	dfunc_down_ref(patch->dfunc);

	xfree(patch);
}

void drop_all_patches(void)
{
	for (size_t k=0; k<hash_table_bucket_count; ++k) {
		struct cds_hlist_head *bucket;

		bucket = &all_patches[k];

		/*
		 * This was first implemented using
		 * cds_hlist_for_each_entry_safe_2().  However, GCC static
		 * analyzer was getting confused.
		 *
		 * By re-reading the bucket first item instead of iterating over
		 * the list while destroying it, the analyzer seems to
		 * appreciate it more.
		 */
		while (1) {
			struct cds_hlist_node *next;
			struct patch_struct *patch;

			next = bucket->next;

			if (!next) {
				break;
			}

			/*
			 * Pre-condition:
			 *
			 * The node that is about to be dropped is the first
			 * item of the bucket.
			 */
			assert(cast(void*, bucket) == cast(void *, next->prev));

			patch = cds_hlist_entry(next, typeof(*patch), main_node);

			drop_patch(patch);

			/*
			 * Post-condition:
			 *
			 * The first item of the bucket is not the node that was
			 * dropped.
			 */
			assert(bucket->next != next);
		}
	}
}

void enable_patch(struct patch_struct *patch)
{
	cds_list_del_init(&patch->pending_node);
	patch->next_state = PATCH_ENABLED;

	if (PATCH_ENABLED == patch->current_state) {
		return;
	}

	cds_list_add(&patch->pending_node,
		     &patches_to_enable);
}

void disable_patch(struct patch_struct *patch)
{
	cds_list_del_init(&patch->pending_node);
	patch->next_state = PATCH_DISABLED;

	if (PATCH_DISABLED == patch->current_state) {
		return;
	}

	cds_list_add(&patch->pending_node,
		     &patches_to_disable);
}

void enable_all_patches(void)
{
	for (size_t k=0; k<hash_table_bucket_count; ++k) {
		struct cds_hlist_head *bucket;
		struct patch_struct *patch;

		bucket = &all_patches[k];
		cds_hlist_for_each_entry_2(patch, bucket, main_node) {
			enable_patch(patch);
		}
	}
}

void disable_all_patches(void)
{
	for (size_t k=0; k<hash_table_bucket_count; ++k) {
		struct cds_hlist_head *bucket;
		struct patch_struct *patch;

		bucket = &all_patches[k];
		cds_hlist_for_each_entry_2(patch, bucket, main_node) {
			disable_patch(patch);
		}
	}
}

/*
 * Patches have an unique ID.  The handle is simply that ID and we can determine
 * if an handle is valid by looking in the global patches table.
 */
struct patch_struct *handle_to_patch(patch_t patch_h)
{
	u64 id                      = patch_h;
	size_t hash_index           = id & (hash_table_bucket_count - 1);
	struct cds_hlist_head *head = &all_patches[hash_index];
	struct patch_struct *patch;

	cds_hlist_for_each_entry_2(patch, head, main_node) {
		if (patch->id == id) {
			return patch;
		}
	}

	return NULL;
}

/*
 * Must be protected by RCU read-side lock.
 */
struct patch_struct *find_patch(uptr addr)
{
	struct patch_struct_ref *ref;
	struct cds_hlist_head *head;
	size_t hash_index;

	hash_index = fast_modpow2(addr, hash_table_bucket_count);
	head       = &patches_addresses_lookup[hash_index];

	cds_hlist_for_each_entry_rcu_2(ref, head, async_node) {

		struct patch_struct *patch = ref->patch;
		uptr begin_addr            = cast(uptr, patch->addr.ex);
		uptr end_addr              = begin_addr + patch_size(patch);

		if ((begin_addr <= addr) &&
		    (addr < end_addr)) {
			return patch;
		}
	}

	return NULL;
}

static const char *abi_to_string(enum patch_abi abi)
{
	switch (abi) {
	case PATCH_ABI_SYSV:
		return "System V";
	}

	panic("invalid patch ABI: %d", abi);
}

static const char *state_to_string(enum patch_state state)
{
	switch (state) {
	case PATCH_DISABLED:
		return "disabled";
	case PATCH_ENABLED:
		return "enabled";
	}

	panic("invalid patch state: %d", state);
}

static const char *exec_model_to_string(enum patch_exec_model_type type)
{
	switch (type) {
	case PATCH_EXEC_MODEL_PROBE:
		return "probe";
	case PATCH_EXEC_MODEL_PROBE_AROUND:
		return "probe-around";
	case PATCH_EXEC_MODEL_PROBE_AROUND_STEP:
		return "probe-around-step";
	case PATCH_EXEC_MODEL_PROBE_RETURN:
		return "probe-return";
	}

	panic("invalid patch execution model: %d", type);
}

static void dump_patch_struct(const struct patch_struct *patch, FILE *fp)
{
	fprintf(fp,
		"\t#:id                 %" PRIu64 "\n"
		"\t#:module             %s\n"
		"\t#:function           %s\n"
		"\t#:instructions       [%zu-%zu)\n"
		"\t#:origin             %p\n"
		"\t#:size               %zu\n"
		"\t#:trampoline         %p\n"
		"\t#:olx                %p-%p\n"
		"\t#:abi                %s\n"
		"\t#:execution-model    %s\n"
		"\t#:current-state      %s\n"
		"\t#:next-state         %s\n",
		patch->id,
		patch->dfunc->module,
		patch->dfunc->sym,
		patch->dfunc_insn_offset,
		patch->dfunc_insn_offset + patch->region_insns_cnt,
		cast(void*, patch_origin(patch)),
		patch_size(patch),
		cast(void*, patch->trampoline.ex),
		cast(void*, patch->olx_addr),
		cast(void*, patch->olx_addr + patch->olx_size),
		abi_to_string(patch->abi),
		exec_model_to_string(patch->exec_model.type),
		state_to_string(patch->current_state),
		state_to_string(patch->next_state));

	dump_patch_struct_arch(patch, fp);

	fputc('\n', fp);
}

void dump_patch(FILE *fp)
{
	fputs("patch:\n", fp);

	for (size_t k=0; k<hash_table_bucket_count; ++k) {
		struct cds_hlist_head *bucket;
		struct patch_struct *patch;

		bucket = &all_patches[k];
		cds_hlist_for_each_entry_2(patch, bucket, main_node) {
			dump_patch_struct(patch, fp);
		}
	}
}
