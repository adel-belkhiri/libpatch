/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <errno.h>
#include <sys/mman.h>

#include <pthread.h>

#include <urcu/urcu-bp.h>

#include "core/internal.h"
#include "mem/alloc.h"
#include "utils/buf.h"
#include "utils/list.h"

static CDS_LIST_HEAD(patches_list);

static void drop_patch_userdata(struct patch_struct *patch)
{
	if (patch->tp.free_user) {
		patch->tp.free_user(patch->tp.user_data);
	}
}

static patch_err make_patch(const struct patch_tp *tp, struct patch_struct **ppatch)
{
	struct patch_struct *patch;
	patch_err err;
	size_t region_size;

	patch = xmalloc(sizeof(*patch));

	patch->patch_addr.ex = cast(void*, tp_origin(tp));

	/*
	 * FIXME:
	 *
	 * It's possible that the program as dlopened a library.  We should
	 * parse /proc/self/maps again.
	 */
	if (!wxe_fill_writable(&patch->patch_addr)) {
		panic("Unknown mapping %p", patch->patch_addr.ex);
	}

	memcpy(&patch->tp, tp, sizeof(struct patch_tp));

	region_size = patch->tp.dfunc->insns_cnt - patch->tp.func_off;

	if (region_size > MAX_REGION_INSN) {
		region_size = MAX_REGION_INSN;
	}

	for (size_t i=0; i<region_size; ++i) {
		patch->insn_sizes[i] = patch_insn(patch, i)->size;
	}

	err = make_patch_arch(patch);

	if (PATCH_OK != err) {
		tracef("Failed to make patch at <%s+%zu>",
		       tp->dfunc->sym, tp->func_off);
		drop_patch_userdata(patch);
		xfree(patch);
		*ppatch = NULL;
	} else {
		CDS_INIT_LIST_HEAD(&patch->node);
		cds_list_add(&patch->node, &patches_list);
		*ppatch = patch;
	}

	return err;
}

static void drop_patch(struct patch_struct *patch)
{
	struct pflow *pflow;

	pflow = drop_patch_arch(patch);

	if (patch->tp.free_user) {
		annotate_pflow(pflow,
			       patch->tp.user_data,
			       patch->tp.free_user);
	}

	gc_mark(pflow);

	cds_list_del(&patch->node);
	xfree(patch);
}

static struct patch_struct_ref *make_patch_ref(struct patch_struct *patch)
{
	struct patch_struct_ref *ref;

	ref = xmalloc(sizeof(*ref));

	ref->hnode.prev = NULL;
	ref->hnode.next = NULL;

	ref->patch     = patch;
	patch->ref_cnt = 1;

	return ref;
}

static void drop_patch_ref(struct patch_struct_ref *ref)
{
	u64 ref_cnt;

	ref_cnt = ref->patch->ref_cnt;

	if (1 == ref_cnt) {
		drop_patch(ref->patch);
	} else {
		ref->patch->ref_cnt = ref_cnt - 1;
	}

	if (!cds_hlist_empty(&ref->hnode)) {
		cds_hlist_del(&ref->hnode);
	}

	xfree(ref);
}

static struct patch_struct_ref *copy_patch_ref(const struct patch_struct_ref *orig)
{
	struct patch_struct_ref *copy;

	if (!orig) {
		copy = NULL;
		goto out;
	}

	copy = xmalloc(sizeof(struct patch_struct_ref));

	orig->patch->ref_cnt += 1;

	memcpy(copy, orig, sizeof(*orig));

	copy->hnode.next = NULL;
	copy->hnode.prev = NULL;

out:
	return copy;
}

static struct cds_hlist_head *current_patches_map = NULL;

struct patch_struct_ref *find_patch(uptr at, struct cds_hlist_head *map)
{
	size_t index;
	struct cds_hlist_head *head;
	struct patch_struct_ref *ref;

	assert_pow2(hash_table_bucket_count);

	index = at & (hash_table_bucket_count - 1);

	if (!map) {
		map = current_patches_map;
		if (!map) {
			return NULL;
		}
	}

	head = &map[index];

	cds_hlist_for_each_entry_2(ref, head, hnode) {

		struct patch_struct *patch;
		uptr addr;

		patch = ref->patch;

		addr = cast(uptr, patch->patch_addr.ex);

		for (size_t i=0; i<patch->region_insns_cnt; ++i) {
			if (addr == at) {
				return ref;
			}

			addr += patch->insn_sizes[i];
		}
	}

	return NULL;
}

static struct cds_hlist_head *make_patches_map(void)
{
	return xcalloc(hash_table_bucket_count, sizeof(struct cds_hlist_head));
}

static struct cds_hlist_head *copy_patches_map(struct cds_hlist_head *orig)
{
	struct patch_struct_ref *opatch, *cpatch;
	struct cds_hlist_head *copy, *ohead, *chead;

	copy = make_patches_map();

	for (size_t i=0; i<hash_table_bucket_count; ++i) {
		ohead = &orig[i];
		chead = &copy[i];

		cds_hlist_for_each_entry_2(opatch, ohead, hnode) {
			cpatch = copy_patch_ref(opatch);
			cds_hlist_add_head(&cpatch->hnode, chead);
		}
	}

	return copy;
}

static void drop_patches_map(struct cds_hlist_head *map)
{
	struct cds_hlist_head *head;
	struct patch_struct_ref *ref, *tmp;

	for (size_t i=0; i<hash_table_bucket_count; ++i) {
		head = &map[i];
		cds_hlist_for_each_entry_safe_2(ref, tmp, head, hnode) {
			drop_patch_ref(ref);
		}
	}

	xfree(map);
}

static patch_err add_patch(struct patch_tp *tp,
			   struct patch_struct_ref **pref,
			   struct cds_hlist_head *map)
{
	struct patch_struct_ref *ref;
	struct patch_struct *patch;
	patch_err ret = PATCH_BUG;

	ret = make_patch(tp, &patch);

	if (PATCH_OK != ret) {
		goto no_patch;
	}

	ret = PATCH_OK;
	ref = make_patch_ref(patch);

	if (0 == patch->region_insns_cnt) {
		tracef("No instruction can be patched");
		goto cant_patch;
	}


	/* Check if collision. */
	for (size_t i=0; i<patch->region_insns_cnt; ++i) {

		uptr addr = patch_insn_addr(patch, i);

		if (find_patch(addr, map)) {
			ret = PATCH_EEXIST;
			tracef("Already a patch at %p",
			       cast(void*, addr));
			drop_patch_ref(ref);
			goto patch_overlap;
		}
	}

	for (size_t i=0; i<patch->region_insns_cnt; ++i) {

		uptr addr;
		size_t index;
		struct patch_struct_ref *copy;
		struct cds_hlist_head *head;

		copy = copy_patch_ref(ref);

		assert_pow2(hash_table_bucket_count);

		addr  = patch_insn_addr(patch, i);
		index = addr & (hash_table_bucket_count - 1);
		head  = &map[index];

		cds_hlist_add_head(&copy->hnode, head);
	}

	*pref = ref;

no_patch:
patch_overlap:
cant_patch:
	RETURN_ERR(ret);
}

static void remove_patch(struct patch_struct *patch, struct cds_hlist_head *map)
{
	for (size_t i=0; i<patch->region_insns_cnt; ++i) {

		struct cds_hlist_head *head;
		struct patch_struct_ref *ref, *tmp;
		uptr addr;
		size_t index;

		addr  = patch_insn_addr(patch, i);
		index = addr & (hash_table_bucket_count - 1);
		head  = &map[index];

		cds_hlist_for_each_entry_safe_2(ref, tmp, head, hnode) {
			if (ref->patch == patch) {
				drop_patch_ref(ref);
			}
		}
	}
}

struct pending_op {
	void                    *data;
	u64                      cookie;
	struct cds_list_head     node;
	struct patch_struct_ref *ref;
	struct patch_tp          tp;
	enum patch_op_type       type;
	bool                     err;
};

static void drop_pending_op(struct pending_op *op)
{
	release_dfunc(op->tp.dfunc);
	cds_list_del(&op->node);
	xfree(op);
}

static struct pending_op *make_pending_op(void)
{
	struct pending_op *op = xmalloc(sizeof(struct pending_op));

	CDS_INIT_LIST_HEAD(&op->node);

	return op;
}

static void drop_all_pendings(struct cds_list_head *Q)
{
	struct pending_op *op, *tmp;

	cds_list_for_each_entry_safe(op, tmp, Q, node) {
		drop_pending_op(op);
	}

	assert(cds_list_empty(Q));
}

static CDS_LIST_HEAD(to_patch);
static CDS_LIST_HEAD(to_unpatch);

__public
patch_err patch_queue(u64 flags, patch_op *op)
{
	static u64 next_cookie = 0;

	struct cds_list_head *Q;
	struct pending_op *pop;
	struct dfunc *dfunc;
	size_t func_insn_offset;
	patch_err ret = PATCH_BUG;

	tracef("patch_queue()");

	switch (op->type) {
	case PATCH_OP_INSTALL:

		if (NULL == op->probe) {
			tracef("op->probe is NULL with PATCH_OP_INSTALL");
			ret = PATCH_EINVAL;
			goto bad_probe;
		}

		Q = &to_patch;

		break;

	case PATCH_OP_UNINSTALL:
		Q = &to_unpatch;
		break;
	default:
		tracef("Invalid operation type: %u", op->type);
		ret = PATCH_EINVAL;
		goto bad_op_type;
	}

	if (flags & PATCH_FENTRY) {
		flags |= PATCH_POST_PROBE;
	}

	/* Symbol + insn offset. */
	if (op->addr.func_sym) {
		func_insn_offset = op->addr.insn_offset;
		ret = disasm_at2(flags,
				 op->addr.func_sym,
				 &func_insn_offset,
				 &dfunc);
	} else {
		ret = disasm_at(flags,
				op->addr.patch_addr,
				&func_insn_offset,
				&dfunc);
	}

	if (PATCH_OK != ret) {
		goto disasm_err;
	}

	pop = make_pending_op();

	pop->data          = op->data;
	pop->type          = op->type;
	pop->tp.flags      = flags;
	pop->tp.probe      = op->probe;
	pop->tp.user_data  = op->user_data;
	pop->tp.free_user  = op->free_user;
	pop->tp.dfunc      = dfunc;
	pop->tp.func_off   = func_insn_offset;
	pop->err           = false;

	acquire_dfunc(dfunc);

	pop->cookie = op->cookie = next_cookie++;

	cds_list_add_tail(&pop->node, Q);
disasm_err:
bad_probe:
bad_op_type:
	RETURN_ERR(ret);
}

__public
patch_err patch_uninstall_all(void)
{
	patch_result *results;
	size_t results_count;
	struct patch_struct *patch;
	patch_err ret = PATCH_BUG;

	tracef("patch_uninstall_all()");

	drop_all_pendings(&to_patch);
	drop_all_pendings(&to_unpatch);

	ret = PATCH_OK;

	cds_list_for_each_entry(patch, &patches_list, node) {

		patch_op op = {
			.type            = PATCH_OP_UNINSTALL,
			.addr.patch_addr = patch_origin(patch)
		};

		patch_queue(0, &op);
	}

	if (PATCH_OK != patch_commit(&results, &results_count)) {
		tracef("Error while commiting");
		ret = PATCH_EFINI;
	}

	patch_drop_results(results, results_count);

	return ret;
}

__public
patch_err patch_cancel(u64 cookie)
{
	struct pending_op *old;
	patch_err ret = PATCH_BUG;

	tracef("patch_cancel()");

	cds_list_for_each_entry(old, &to_patch, node) {
		if (old->cookie == cookie) {
			goto found;
		}
	}

	cds_list_for_each_entry(old, &to_unpatch, node) {
		if (old->cookie == cookie) {
			goto found;
		}
	}

	tracef("Invalid cookie: %" PRIu64, cookie);
	ret = PATCH_EINVAL;

	goto nope;
found:
	ret = PATCH_OK;
	drop_pending_op(old);
nope:
	RETURN_ERR(ret);
}

static void synchronize_maps(struct cds_hlist_head *new_map)
{
	struct cds_hlist_head *old_map;

	old_map = current_patches_map;

	rcu_assign_pointer(current_patches_map, new_map);

	if (!old_map) {
		return;
	}

	synchronize_rcu_bp();

	drop_patches_map(old_map);
}

__public
patch_err patch_commit(patch_result **presults, size_t *pcount)
{
	patch_result *results;
	struct cds_hlist_head *map;
	struct pending_op *op;
	patch_err ret = PATCH_BUG;

	tracef("patch_commit()");

	buf_new(results);

	if (cds_list_empty(&to_patch) && cds_list_empty(&to_unpatch)) {
		ret = PATCH_OK;
		tracef("Nothing to do");
		goto no_op;
	}

	map = copy_patches_map(current_patches_map);

	/*
	 * 1) Remove the tracepoints in the binary.  After this, it's guaranteed
	 * that removed tracepoints can not be dereference in the cache.
	 *
	 * It's guaranteed that after this step, patched regions are fully
	 * restored with their original instructions across all cores and that
	 * no threads are executing instructions in any old OLB.
	 *
	 * Unpatching is seperated in three phases just like patching.  See the
	 * last step for details.
	 */
	unpatch_begin_arch();
	cds_list_for_each_entry(op, &to_unpatch, node) {

		uptr origin;
		patch_result *result;

		origin = tp_origin(&op->tp);

		op->ref = copy_patch_ref(find_patch(origin, map));

		if (op->ref){
			remove_patch(op->ref->patch, map);
			unpatch_arch(op->ref->patch);
			continue;

		}

		tracef("No patch at %p", cast(void*, origin));

		result = buf_alloc(results);

		result->data   = op->data;
		result->cookie = op->cookie;
		result->error  = PATCH_ENEXIST;
	}
	unpatch_end_arch();

	/*
	 * 2) Deallocated the memory of the removed tracepoints.
	 *
	 * This include trampoline and architecture dependant informations.  The
	 * cache is not yet synchronize and thus has invalid information.  For
	 * example, some entries in the cache can have trampoline that were
	 * release from a tracepoints.  However from step 1), it's guaranteed
	 * that these entries will not be used by any tracepoint.
	 */
	cds_list_for_each_entry(op, &to_unpatch, node) {
		if (op->ref) {
			drop_patch_ref(op->ref);
		}
	}

	/*
	 * 3) Allocated the memory for the new tracepoints.
	 *
	 * We do the allocation of new tracepoints after deallocation of old
	 * tracepoints for better resource management.
	 */
	cds_list_for_each_entry(op, &to_patch, node) {

		patch_result *result;
		patch_err err;

		err = add_patch(&op->tp, &op->ref, map);

		if (PATCH_OK == err) {
			continue;
		}

		result = buf_alloc(results);

		result->data   = op->data;
		result->cookie = op->cookie;
		result->error  = err;
	}

	/*
	 * 4) Swap the maps.
	 */
	synchronize_maps(map);

	/*
	 * 5) Install the new tracepoints in the binary.  Patching is seperated
	 * in three phases in order to reduce synchronization overhead on some
	 * architectures.
	 *
	 * For example, on x86-64, it's necessary to do a threads synchronization
	 * followed by cores synchronization.  But this can be done only one
	 * time if we batch the patches together.
	 */
	patch_begin_arch();
	cds_list_for_each_entry(op, &to_patch, node) {
		if (op->ref) {
			patch_arch(op->ref->patch);
			drop_patch_ref(op->ref);
		}
	}
	patch_end_arch();

	/* Cleanup defered operations. */
	drop_all_pendings(&to_patch);
	drop_all_pendings(&to_unpatch);

	if (0 == buf_cnt(results)) {
		ret = PATCH_OK;
	} else {
		ret = PATCH_EFAIL;
	}

no_op:
	*presults = results;
	*pcount   = buf_cnt(results);

	RETURN_ERR(ret);
}

__public
patch_err patch_drop_results(patch_result *results, size_t results_cnt)
{
	patch_err ret = PATCH_BUG;

	tracef("patch_drop_results()");

	ret = PATCH_OK;

	buf_del(results);

	RETURN_ERR(ret);
}

__public
patch_err patch_init(const patch_opt *opts, size_t opts_cnt)
{
	char **debug_paths;
	size_t bucket_pow2;
	const char *filter_module;
	patch_err ret = PATCH_BUG;

	tracef("patch_init()");

	filter_module = NULL;
	bucket_pow2   = 12;

	buf_new(debug_paths);

	for (size_t i=0; i<opts_cnt; ++i) {

		if (PATCH_OK == patch_configure(&opts[i])) {
			continue;
		}

		switch (opts[i].what) {
		case PATCH_OPT_HASHMAP_POW2_SIZE:
			bucket_pow2 = opts[i].size;
			break;
		case PATCH_OPT_DEBUG_PATH_STR:
			buf_push(debug_paths, cast(char**, &opts[i].str));
			break;
		case PATCH_OPT_WXE_BOOLEAN:
			enable_wxe = opts[i].boolean;
			break;
		case PATCH_OPT_FILTER_MODULE_STR:
			filter_module = opts[i].str;
			break;
		default:
			break;
		}
	}

	hash_table_bucket_count = (1 << bucket_pow2);

	current_patches_map = make_patches_map();

#define init_or_oops(func, oops, ...)		\
	({					\
		ret = func(__VA_ARGS__);	\
						\
		if (PATCH_OK != ret) goto oops;	\
	})

	/* Null terminated. */
	{
		char *null = NULL;
		buf_push(debug_paths, &null);
	}


	init_or_oops(init_const, const_oops);
	init_or_oops(init_gc, gc_oops);
	init_or_oops(init_trampoline, trampoline_oops);
	init_or_oops(init_olx, olx_oops);
	init_or_oops(init_tls, tls_oops);
	init_or_oops(init_disasm, disasm_oops);
	init_or_oops(init_dwarf, dwarf_oops, debug_paths, filter_module);
	init_or_oops(init_wxe, wxe_oops);
	init_or_oops(patch_init_arch, arch_oops, opts, opts_cnt);

#undef init_or_oops
	ret = PATCH_OK;

	goto out;

arch_oops:
	fini_wxe();
wxe_oops:
	fini_dwarf();
dwarf_oops:
	fini_disasm();
disasm_oops:
	fini_tls();
tls_oops:
	fini_olx();
olx_oops:
	fini_trampoline();
trampoline_oops:
	fini_gc();
gc_oops:
const_oops:
	drop_patches_map(current_patches_map);
	current_patches_map = NULL;
out:
	RETURN_ERR(ret);
}

__public
patch_err patch_fini(void)
{
	patch_err ret = PATCH_BUG;

	tracef("patch_fini()");

	if (!current_patches_map) {
		ret = PATCH_EINIT;
		goto not_initialized;
	}

	ret = patch_uninstall_all();

	patch_gc(PATCH_GC_ALL, PATCH_GC_PFLOW_SYNC);

	synchronize_maps(NULL);

	patch_fini_arch();

	fini_wxe();
	fini_disasm();
	fini_dwarf();
	fini_tls();
	fini_trampoline();
	fini_olx();
	fini_gc();

not_initialized:
	RETURN_ERR(ret);
}

__public
patch_err patch_configure(const patch_opt *opt)
{
	patch_err ret;

	tracef("patch_configure()");

	ret = PATCH_OK;

	switch (opt->what) {
	case PATCH_OPT_PANIC_HOOK:
		panic_hook = opt->ptr;
		break;
	default:
		ret = PATCH_ECONF;
		tracef("Invalid configuration type: %d", opt->what);
		break;
	}

	RETURN_ERR(ret);
}
