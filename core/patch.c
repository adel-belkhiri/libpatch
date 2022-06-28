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
#include "utils/page.h"

static struct patch_struct *alloc_patch(void)
{
	struct patch_struct *patch;

	patch = xmalloc(sizeof(*patch));

	patch->ref_cnt = xmalloc(sizeof(*patch->ref_cnt));

	*(patch->ref_cnt) = 1;

	patch->hnode.next = NULL;
	patch->hnode.prev = NULL;

	return patch;
}

static void drop_patch(struct patch_struct *patch)
{
	u64 ref_cnt;

	ref_cnt = *(patch->ref_cnt);

	if (1 == ref_cnt) {
		drop_patch_arch(patch);
		xfree(patch->ref_cnt);
	} else {
		*(patch->ref_cnt) = ref_cnt - 1;
	}

	if (!cds_hlist_empty(&patch->hnode)) {
		cds_hlist_del(&patch->hnode);
	}

	xfree(patch);
}

static struct patch_struct *copy_patch(const struct patch_struct *orig)
{
	struct patch_struct *copy = xmalloc(sizeof(struct patch_struct));

	*(orig->ref_cnt) += 1;

	memcpy(copy, orig, sizeof(struct patch_struct));

	copy->hnode.next = NULL;
	copy->hnode.prev = NULL;

	return copy;
}

static struct cds_hlist_head *current_patches_map = NULL;

struct patch_struct *find_patch(uptr at, struct cds_hlist_head *map)
{
	size_t index;
	struct cds_hlist_head *head;
	struct patch_struct *ret;

	assert_pow2(hash_table_bucket_count);

	index = at & (hash_table_bucket_count - 1);

	if (map) {
		head = &map[index];
	} else {
		head = &current_patches_map[index];
	}

	cds_hlist_for_each_entry_2(ret, head, hnode) {
		if (patch_origin(ret) == at) {
			return ret;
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
	struct patch_struct *opatch, *cpatch;
	struct cds_hlist_head *copy, *ohead, *chead;

	copy = make_patches_map();

	for (size_t i=0; i<hash_table_bucket_count; ++i) {
		ohead = &orig[i];
		chead = &copy[i];

		cds_hlist_for_each_entry_2(opatch, ohead, hnode) {
			cpatch = copy_patch(opatch);
			cds_hlist_add_head(&cpatch->hnode, chead);
		}
	}

	return copy;
}

static void drop_patches_map(struct cds_hlist_head *map)
{
	struct cds_hlist_head *head;
	struct patch_struct *patch, *tmp;

	for (size_t i=0; i<hash_table_bucket_count; ++i) {
		head = &map[i];
		cds_hlist_for_each_entry_safe_2(patch, tmp, head, hnode) {
			drop_patch(patch);
		}
	}

	xfree(map);
}

static patch_err make_patch(struct patch_tp *tp, struct patch_struct **ppatch, struct cds_hlist_head *map)
{
	patch_err ret;
	struct patch_struct *patch;

	INIT_ERR(ret, "add_tracepoint");

	patch = alloc_patch();

	patch->probe            = tp->probe;
	patch->post_probe       = tp->post_probe;
	patch->user_data        = tp->user_data;
	patch->orig_insns_count = 0;

	ret = make_patch_arch(tp, patch);

	if (PATCH_OK != ret) {
		drop_patch(patch);
		goto arch_fail;
	}

	if (patch->orig_insns_count == 0) {
		err_push("No instruction can be patched");
		goto cant_patch;
	}

	/* For W^X. */
	patch->patch_addr.ex = cast(void*, patch->orig_insns[0].address);

	/*
	 * FIXME:
	 *
	 * It's possible that the program as dlopened a library.  We should
	 * parse /proc/self/maps again.
	 */
	if (!wxe_fill_writable(&patch->patch_addr)) {
		panic("Unknown mapping %p", patch->patch_addr.ex);
	}

	for (size_t i=0; i<patch->orig_insns_count; ++i) {

		uptr at = patch_origin(patch);

		if (find_patch(at, map)) {
			ret = PATCH_EEXIST;
			err_push("Already a patch at %p", at);
			drop_patch(patch);
			goto patch_overlap;
		}
	}

	{
		size_t index;
		struct cds_hlist_head *head;

		assert_pow2(hash_table_bucket_count);

		index = patch_origin(patch) & (hash_table_bucket_count - 1);
		head  = &map[index];

		cds_hlist_add_head(&patch->hnode, head);
	}

	*ppatch = patch;

patch_overlap:
cant_patch:
arch_fail:
	RETURN_ERR(ret);
}

struct pending_op {
	u64 cookie;
	struct cds_list_head node;
	struct patch_struct *patch;
	struct patch_tp tp;
	enum patch_op_type type;
	bool err;
};

static void drop_pending_op(struct pending_op *op)
{
	cds_list_del(&op->node);

	if (op->tp.insns) {
		cs_free(op->tp.insns, op->tp.insns_cnt);
	}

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
	patch_err ret;
	cs_insn *insns;
	uptr addr, func_addr;
	size_t insns_cnt;
	size_t func_insn_offset;

	RESET_ERR(ret, "patch_queue(%" PRIu64 ", op.type=%u)",
		  flags, op->type);

	switch (op->type) {
	case PATCH_OP_INSTALL:

		if (NULL == op->probe) {
			err_push("Probe is NULL");
			ret = PATCH_EINVAL;
			goto bad_probe;
		}

		Q = &to_patch;

		break;

	case PATCH_OP_UNINSTALL:
		Q = &to_unpatch;
		break;
	default:
		err_push("Invalid operation type");
		ret = PATCH_EINVAL;
		goto bad_op_type;
	}

	if ((flags & PATCH_FENTRY) &&
	    (NULL != op->addr.func_sym)) {
		op->addr.insn_offset = 0;
	}

	/* Symbol + insn offset. */
	if (op->addr.func_sym) {
		func_insn_offset = op->addr.insn_offset;
		ret = disasm_at2(op->addr.func_sym,
				 func_insn_offset,
				 &addr,
				 &func_addr,
				 &insns, &insns_cnt);
	} else {
		addr = op->addr.patch_addr;
		ret  = disasm_at(op->addr.patch_addr,
				 &func_addr,
				 &func_insn_offset,
				 &insns, &insns_cnt);
	}

	if (PATCH_OK != ret) {
		goto disasm_err;
	}

	pop = make_pending_op();

	pop->type          = op->type;
	pop->tp.flags      = flags;
	pop->tp.probe      = op->probe;
	pop->tp.post_probe = op->post_probe;
	pop->tp.user_data  = op->user_data;
	pop->tp.addr       = addr;
	pop->tp.func_addr  = func_addr;
	pop->tp.func_off   = func_insn_offset;
	pop->tp.insns_cnt  = insns_cnt;
	pop->tp.insns      = insns;
	pop->err           = false;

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
	patch_err ret;
	patch_result *results;
	size_t results_count;

	drop_all_pendings(&to_patch);
	drop_all_pendings(&to_unpatch);

	ret = PATCH_OK;

	for (size_t i=0; i<hash_table_bucket_count; ++i) {

		struct patch_struct *patch;
		struct cds_hlist_head *head;

		head = &current_patches_map[i];

		cds_hlist_for_each_entry_2(patch, head, hnode) {

			patch_op op = {
				.type            = PATCH_OP_UNINSTALL,
				.addr.func_sym   = NULL,
				.addr.patch_addr = patch_origin(patch),
			};

			patch_queue(0, &op);
		}
	}

	if (PATCH_OK != patch_commit(&results, &results_count)) {
		err_push("Error while commiting");
		ret = PATCH_EFINI;
	}

	patch_drop_results(results);

	return ret;
}

__public
patch_err patch_cancel(u64 cookie)
{
	patch_err ret;
	struct pending_op *old;

	RESET_ERR(ret, "patch_cancel(%" PRIu64 ")", cookie);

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

	err_push("Invalid cookie" );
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
#define push_result_primitive(ID, COOKIE, ERR)				\
	do {								\
		patch_err ID = (ERR);					\
									\
		if (PATCH_OK != ID) {					\
			patch_result *result;				\
			if (count == size) {				\
				size *= 2;				\
				results = xrealloc(results,		\
						   sizeof(*result) *	\
						   size);		\
			}						\
			result = &results[count++];			\
			result->cookie  = (COOKIE);			\
			result->error   = ID;				\
			result->details =				\
				strdup(flush_err(err_map_str(ID)));	\
									\
		}							\
	} while(0)

#define push_result(COOKIE, ERR)				\
	push_result_primitive(MAKE_ID(result_err), COOKIE, ERR)

	patch_err ret;
	patch_result *results;
	size_t size;
	size_t count;
	struct cds_hlist_head *map;
	struct pending_op *op;

	err_reset();

	count   = 0;
	size    = 1;
	results = xmalloc(sizeof(patch_result) * size);

	if (cds_list_empty(&to_patch) && cds_list_empty(&to_unpatch)) {
		ret = PATCH_OK;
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

		op->patch = find_patch(op->tp.addr, map);

		if (!op->patch){
			err_push("No patch at %p", op->tp.addr);
			push_result(op->cookie, PATCH_ENEXIST);
		} else {
			cds_hlist_del(&op->patch->hnode);
			unpatch_arch(op->patch);
		}

		err_reset();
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
		if (op->patch) {
			drop_patch(op->patch);
		}
	}

	/*
	 * 3) Allocated the memory for the new tracepoints.
	 *
	 * We do the allocation of new tracepoints after deallocation of old
	 * tracepoints for better resource management.
	 */
	cds_list_for_each_entry(op, &to_patch, node) {
		push_result(op->cookie,
			    make_patch(&op->tp, &op->patch, map));
		err_reset();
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
		if (op->patch) {
			patch_arch(op->patch);
		}
	}
	patch_end_arch();

	/* Cleanup defered operations. */
	drop_all_pendings(&to_patch);
	drop_all_pendings(&to_unpatch);

	if (0 == count) {
		ret = PATCH_OK;
	} else {
		ret = PATCH_EFAIL;
	}

no_op:
	*presults = results;
	*pcount   = count;

	RETURN_ERR(ret);

#undef push_result
#undef push_result_primitive
}

__public
patch_err patch_drop_results(patch_result *results)
{
	patch_err ret;

	/* Force cleaning error. */
	err_reset();

	ret = PATCH_OK;

	free(results->details);
	xfree(results);

	RETURN_ERR(ret);
}

__public
patch_err patch_init(const patch_opt *opts, size_t opts_cnt)
{
	patch_err ret;
	char **debug_paths;
	bool enable_wxe;
	size_t bucket_pow2;
	const char *filter_module;

	/* Early init of error. */
	init_err();

	RESET_ERR(ret, "patch_init(opts_cnt=%zu)", opts_cnt);

	filter_module = NULL;
	enable_wxe    = false;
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
	init_or_oops(init_rseq, rseq_oops);
	init_or_oops(init_trampoline, trampoline_oops);
	init_or_oops(init_olx, olx_oops);
	init_or_oops(init_dwarf, dwarf_oops, debug_paths, filter_module);
	init_or_oops(init_wxe, wxe_oops, enable_wxe);
	init_or_oops(init_disasm, disasm_oops);
	init_or_oops(patch_init_arch, arch_oops, opts, opts_cnt);

#undef init_or_oops
	ret = PATCH_OK;

	goto out;

arch_oops:
	fini_disasm();
disasm_oops:
	fini_wxe();
wxe_oops:
	fini_dwarf();
dwarf_oops:
	fini_olx();
olx_oops:
	fini_trampoline();
trampoline_oops:
	fini_rseq();
rseq_oops:
const_oops:
	drop_patches_map(current_patches_map);
	current_patches_map = NULL;
out:
	RETURN_ERR(ret);
}

__public
patch_err patch_fini(void)
{
	patch_err ret;

	if (!current_patches_map) {
		ret = PATCH_EINIT;
		goto not_initialized;
	}

	RESET_ERR(ret, "patch_fini()");

	ret = patch_uninstall_all();

	drop_patches_map(current_patches_map);
	current_patches_map = NULL;

	patch_fini_arch();

	(void)fini_disasm();
	(void)fini_dwarf();

	fini_olx();
	fini_trampoline();
	fini_rseq();
	fini_wxe();

	fini_err();
not_initialized:
	RETURN_ERR(ret);
}

__public
const char *patch_error_string(void)
{
	return flush_err(err_map_str(last_err));
}

__public
patch_err patch_configure(const patch_opt *opt)
{
	patch_err ret;

	RESET_ERR(ret, "patch_configure(%d)", opt->what);

	ret = PATCH_OK;

	switch (opt->what) {
	case PATCH_OPT_PANIC_HOOK:
		panic_hook = opt->ptr;
		break;
	default:
		ret = PATCH_ECONF;
		err_push("Invalid configuration type");
		break;
	}

	RETURN_ERR(ret);
}
