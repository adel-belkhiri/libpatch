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
#include "core/last-error.h"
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

/*
 * Global RCU list of published OLX mapping snapshots.  Zero-initialized: a NULL
 * `next' is the empty-list state.  The head is static and never freed, so a
 * retired snapshot's reclaim callback can safely unlink itself even after its
 * owning patch_struct has been freed.
 */
struct cds_hlist_head olx_snapshots;
uptr olx_hull_lo = UINTPTR_MAX;
uptr olx_hull_hi = 0;

struct patch_reclaim_entry {
	void *data;
	void (*reclaim)(void *);
};

struct patch_pflow_reclaim {
	size_t entries_cnt;
	struct patch_reclaim_entry entries[2];
};

struct patch_deferred_reclaim {
	size_t ref_cnt;
	bool dropped;
	size_t entries_cnt;
	struct patch_reclaim_entry entries[ARCH_MAX_REGION_INSN];
};

static struct patch_deferred_reclaim *make_patch_deferred_reclaim(void)
{
	struct patch_deferred_reclaim *reclaim;

	reclaim = xmalloc(sizeof(*reclaim));
	reclaim->ref_cnt = 1;
	reclaim->dropped = false;
	reclaim->entries_cnt = 0;

	return reclaim;
}

static void patch_deferred_reclaim_get(struct patch_deferred_reclaim *reclaim)
{
	assert(reclaim);
	assert(reclaim->ref_cnt > 0);
	++reclaim->ref_cnt;
}

static void patch_deferred_reclaim_add(struct patch_deferred_reclaim *reclaim,
				       void *data, void (*free_user_data)(void *))
{
	assert(reclaim);
	assert(free_user_data);
	assert(reclaim->entries_cnt <
	       sizeof(reclaim->entries) / sizeof(reclaim->entries[0]));

	reclaim->entries[reclaim->entries_cnt++] =
		(struct patch_reclaim_entry) {
			.data = data,
			.reclaim = free_user_data,
		};
}

static void patch_deferred_reclaim_capture(struct patch_struct *patch)
{
	struct patch_deferred_reclaim *reclaim = patch->deferred_reclaim;

	if (!reclaim || reclaim->dropped) {
		return;
	}

	switch (patch->exec_model.type) {
	case PATCH_EXEC_MODEL_PROBE:             /* fall through */
	case PATCH_EXEC_MODEL_PROBE_AROUND:      /* fall through */
	case PATCH_EXEC_MODEL_PROBE_RETURN:	 /* fall through */
		if (patch->exec_model.probe.free_user_data) {
			patch_deferred_reclaim_add(reclaim,
						   patch->exec_model.probe.user_data,
						   patch->exec_model.probe.free_user_data);
		}
		break;
	default:
		break;
	}

	for (size_t k=1; k<patch->region_insns_cnt; ++k) {
		struct patch_overlap_child *child = &patch->overlap_children[k];
		if (!child->used) {
			continue;
		}
		if (child->exec_model.probe.free_user_data) {
			patch_deferred_reclaim_add(reclaim,
						   child->exec_model.probe.user_data,
						   child->exec_model.probe.free_user_data);
		}
	}

	reclaim->dropped = true;
}

static void patch_deferred_reclaim_put(void *data)
{
	struct patch_deferred_reclaim *reclaim = data;

	assert(reclaim);
	assert(reclaim->ref_cnt > 0);

	--reclaim->ref_cnt;
	if (reclaim->ref_cnt != 0) {
		return;
	}

	assert(reclaim->dropped);
	for (size_t i=0; i<reclaim->entries_cnt; ++i) {
		reclaim->entries[i].reclaim(reclaim->entries[i].data);
	}

	xfree(reclaim);
}

static void patch_pflow_reclaim_add(struct patch_pflow_reclaim **pbundle,
				    void *data, void (*reclaim)(void *))
{
	struct patch_pflow_reclaim *bundle = *pbundle;

	assert(reclaim);

	if (!bundle) {
		bundle = xmalloc(sizeof(*bundle));
		bundle->entries_cnt = 0;
		*pbundle = bundle;
	}

	assert(bundle->entries_cnt <
	       sizeof(bundle->entries) / sizeof(bundle->entries[0]));

	bundle->entries[bundle->entries_cnt++] =
		(struct patch_reclaim_entry) {
			.data = data,
			.reclaim = reclaim,
		};
}

static void patch_pflow_reclaim_run(void *data)
{
	struct patch_pflow_reclaim *bundle = data;

	for (size_t i=0; i<bundle->entries_cnt; ++i) {
		bundle->entries[i].reclaim(bundle->entries[i].data);
	}

	xfree(bundle);
}

void publish_olx_snapshot(struct patch_struct *patch)
{
	struct patch_olx_snapshot *snap;

	snap = xmalloc(sizeof(*snap));

	cds_hlist_init(&snap->node);

	snap->olx_addr         = patch->olx_addr;
	snap->olx_size         = patch->olx_size;
	snap->region_insns_cnt = patch->region_insns_cnt;

	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		snap->olx_offsets[k]   = patch->arch.olx_offsets[k];
		snap->entry_offsets[k] = patch->arch.entry_offsets[k];
		snap->region_addrs[k]  = patch_insn_addr(patch, k);
	}

	/*
	 * Widen the hull before the snapshot becomes reachable: a reader that
	 * finds it in the list then also passes the hull check.  Writers are
	 * serialized (see `olx_snapshots), readers load the bounds atomically.
	 */
	if (snap->olx_size != 0) {
		uptr lo = snap->olx_addr;
		uptr hi = snap->olx_addr + snap->olx_size;

		if (lo < __atomic_load_n(&olx_hull_lo, __ATOMIC_RELAXED)) {
			__atomic_store_n(&olx_hull_lo, lo, __ATOMIC_RELEASE);
		}
		if (hi > __atomic_load_n(&olx_hull_hi, __ATOMIC_RELAXED)) {
			__atomic_store_n(&olx_hull_hi, hi, __ATOMIC_RELEASE);
		}
	}

	/*
	 * Publish to the reverse-map list before exposing the snapshot through
	 * patch->olx_snapshot, so that once a reader can reach it via the
	 * per-patch pointer it is also reachable through olx_snapshots.
	 */
	cds_hlist_add_head_rcu(&snap->node, &olx_snapshots);

	__atomic_store_n(&patch->olx_snapshot, snap, __ATOMIC_RELEASE);
}

void reclaim_olx_snapshot(void *data)
{
	struct patch_olx_snapshot *snap = data;

	/*
	 * Fired from the GC reclaim path once no thread is executing inside the
	 * retired OLX buffer.  A concurrent reverse-map walker may still hold a
	 * pointer to this snapshot, so wait for an RCU grace period after
	 * unlinking before freeing.
	 */
	cds_hlist_del_rcu(&snap->node);
	synchronize_rcu_bp();
	xfree(snap);
}

void annotate_patch_olx_pflow(struct pflow *pflow,
			      struct patch_struct *patch,
			      struct patch_olx_snapshot *snap)
{
	struct patch_pflow_reclaim *bundle = NULL;

	if (snap) {
		patch_pflow_reclaim_add(&bundle, snap, reclaim_olx_snapshot);
	}

	if (patch->deferred_reclaim) {
		patch_deferred_reclaim_get(patch->deferred_reclaim);
		patch_pflow_reclaim_add(&bundle,
					patch->deferred_reclaim,
					patch_deferred_reclaim_put);
	}

	if (bundle) {
		annotate_pflow(pflow, bundle, patch_pflow_reclaim_run);
	}
}

static bool patch_region_index_for_addr(const struct patch_struct *patch, uptr addr,
					size_t *region_idx)
{
	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		if (patch_insn_addr(patch, k) == addr) {
			if (region_idx) {
				*region_idx = k;
			}
			return true;
		}
	}

	return false;
}

static patch_status add_overlap_child(struct patch_struct *parent,
				      size_t region_idx,
				      const struct patch_exec_model *exec_model,
				      const struct patch_attr *attr, bool gpr_only,
				      struct patch_struct **ppatch)
{
	patch_status ret;
	struct patch_overlap_child *child;

	if (region_idx == 0 || region_idx >= parent->region_insns_cnt) {
		return PATCH_ERR_FAIL;
	}

	switch (exec_model->type) {
	case PATCH_EXEC_MODEL_PROBE:
	case PATCH_EXEC_MODEL_PROBE_AROUND:
		break;
	default:
		return push_error(PATCH_ERR_EXEC_MODEL_VIOLATION,
				  "execution model not supported for overlapping patch",
				  "%d", exec_model->type);
	}

	child = &parent->overlap_children[region_idx];
	if (child->used) {
		return push_error(PATCH_ERR_FAIL,
				  "overlapping patch already exists at relocated instruction",
				  "#:address %p",
				  cast(void*, patch_insn_addr(parent, region_idx)));
	}

	ret = patch_check_overlap_supported(parent, region_idx, exec_model);
	if (PATCH_OK != ret) {
		return ret;
	}

	child->used = true;
	child->gpr_only = gpr_only;
	memcpy(&child->exec_model, exec_model, sizeof(child->exec_model));
	child->abi = attr->abi;

	ret = patch_rebuild_olx_for_overlap(parent);
	if (PATCH_OK != ret) {
		memset(child, 0, sizeof(*child));
		return ret;
	}

	if (ppatch) {
		*ppatch = parent;
	}
	return PATCH_OK;
}

patch_status make_patch(size_t dfunc_insn_offset,
			struct dfunc *dfunc,
			const struct patch_exec_model *exec_model,
			const struct patch_attr *attr, bool gpr_only,
			struct patch_struct **ppatch)
{
	patch_status ret = PATCH_BUG;
	struct patch_struct *patch;

	assert(dfunc_insn_offset < dfunc->insns_cnt);

	/*
	 * Collision!  A patch is already at that address.
	 */
	{
		uptr addr = dfunc->insns[dfunc_insn_offset].address;
		struct patch_struct *parent = find_patch(addr);
		if (parent) {
			size_t region_idx = 0;
			if (patch_region_index_for_addr(parent, addr, &region_idx)) {
				ret = add_overlap_child(parent, region_idx, exec_model,
						attr, gpr_only, ppatch);
			} else {
				ret = PATCH_ERR_FAIL;
			}
			goto out;
		}
	}

	patch = xmalloc(sizeof(struct patch_struct));

	cds_hlist_init(&patch->main_node);
	CDS_INIT_LIST_HEAD(&patch->pending_node);

	patch->id = patch_id++;

	patch->dfunc             = dfunc_up_ref(dfunc);
	patch->dfunc_insn_offset = dfunc_insn_offset;

	patch->olx_addr = 0;
	patch->olx_size = 0;
	patch->olx_snapshot = NULL;
	patch->deferred_reclaim = make_patch_deferred_reclaim();
	memset(patch->overlap_children, 0, sizeof(patch->overlap_children));
	memset(&patch->arch, 0, sizeof(patch->arch));

	/* Fill patch->addr */
	wxe_addresses_pair(&patch->addr,
			   dfunc->insns[dfunc_insn_offset].address);

	/* Fill patch->trampoline */
	wxe_addresses_init(&patch->trampoline);

	memcpy(&patch->exec_model, exec_model, sizeof(*exec_model));

	patch->gpr_only      = gpr_only;
	patch->abi           = attr->abi;
	patch->current_state = PATCH_DISABLED;
	patch->next_state    = PATCH_DISABLED;
	patch->last_state    = PATCH_DISABLED;

	ret = make_patch_arch(patch, attr);

	if (PATCH_OK != ret) {
	collision:
		dfunc_down_ref(patch->dfunc);
		if (patch->deferred_reclaim) {
			xfree(patch->deferred_reclaim);
		}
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

	/*
	 * Publish the initial OLX mapping snapshot.  make_patch_arch() above has
	 * already built the OLX buffer (via connect_patch_flow), so olx_addr and
	 * arch.olx_offsets are valid here.  Publishing after the collision checks
	 * keeps the `collision' error path (which only xfree()s the patch) free
	 * of a dangling snapshot.
	 */
	publish_olx_snapshot(patch);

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

	patch_deferred_reclaim_capture(patch);

	if (PATCH_DISABLED == patch->last_state && patch->olx_snapshot) {
		reclaim_olx_snapshot(patch->olx_snapshot);
		patch->olx_snapshot = NULL;
	}

	pflow = drop_patch_arch(patch);

	if (!pflow) {
		if (patch->deferred_reclaim) {
			patch_deferred_reclaim_put(patch->deferred_reclaim);
			patch->deferred_reclaim = NULL;
		}
		return;
	}

	annotate_patch_olx_pflow(pflow, patch, patch->olx_snapshot);
	patch->olx_snapshot = NULL;

	gc_mark(pflow);

	if (patch->deferred_reclaim) {
		patch_deferred_reclaim_put(patch->deferred_reclaim);
		patch->deferred_reclaim = NULL;
	}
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

	for (size_t k=1; k<patch->region_insns_cnt; ++k) {
		const struct patch_overlap_child *child = &patch->overlap_children[k];
		if (!child->used) {
			continue;
		}

		fprintf(fp,
			"\t#:overlap-child     %zu %p %s\n",
			k,
			cast(void*, patch_insn_addr(patch, k)),
			exec_model_to_string(child->exec_model.type));
	}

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
