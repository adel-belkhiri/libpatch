/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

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
static size_t bucket_cnt = 0;

struct patch_struct *find_patch(uptr at, struct cds_hlist_head *map)
{
	size_t index;
	struct cds_hlist_head *head;
	struct patch_struct *ret;

	assert_pow2(bucket_cnt);

	index = at & (bucket_cnt - 1);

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
	return xcalloc(bucket_cnt, sizeof(struct cds_hlist_head));
}

static struct cds_hlist_head *copy_patches_map(struct cds_hlist_head *orig)
{
	struct patch_struct *opatch, *cpatch;
	struct cds_hlist_head *copy, *ohead, *chead;

	copy = make_patches_map();

	for (size_t i=0; i<bucket_cnt; ++i) {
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

	for (size_t i=0; i<bucket_cnt; ++i) {
		head = &map[i];
		cds_hlist_for_each_entry_safe_2(patch, tmp, head, hnode) {
			drop_patch(patch);
		}
	}

	xfree(map);
}

static patch_err make_patch(struct patch_tp *tp, struct patch_struct **ppatch, struct cds_hlist_head *map)
{
	size_t region_total_size;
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

	for (size_t i=0; i<patch->orig_insns_count; ++i) {

		uptr at = patch_origin(patch);

		if (find_patch(at, map)) {
			ret = PATCH_EEXIST;
			err_push("Already a patch at %p", at);
			drop_patch(patch);
			goto patch_overlap;
		}
	}

	region_total_size = 0;

	for (size_t i=0; i<patch->orig_insns_count; ++i) {
		region_total_size += patch->orig_insns[i].size;
	}

	/* FIXME: Does not work on W^X system. */
	if (make_region_rwx(patch_origin(patch), region_total_size)) {
		ret = PATCH_ESYS;
		err_push("make_regionx_rwx(%p, %zu)",
			 patch_origin(patch),
			 region_total_size);
		drop_patch(patch);
		goto bad_mem_protection;
	}

	{
		size_t index;
		struct cds_hlist_head *head;

		index = patch_origin(patch) & (bucket_cnt - 1);
		head  = &map[index];

		cds_hlist_add_head(&patch->hnode, head);
	}


	*ppatch = patch;

patch_overlap:
bad_mem_protection:
cant_patch:
arch_fail:
	RETURN_ERR(ret);
}

#define for_each(var, lst) for (typeof(lst) var = lst; var; var = var->next)

#define add_to_list(var, lst)			\
	({					\
		var->next = *lst;		\
		*lst      = var;		\
	})

static inline void *del_from_list(void *val, size_t sizeof_val,
				  size_t memb_offset, size_t next_offset,
				  void **head)
{
	void **pp;
	void *p;

	pp = head;

	while (NULL != (p = *pp)) {
		if (0 == memcmp(val, p + memb_offset, sizeof_val)) {
			memcpy(pp, p + next_offset, sizeof(void*));
			return p;
		}

		pp = p + next_offset;
	}

	return NULL;
}
#define del_from_list(val, memb, lst)			\
	del_from_list(&val,  sizeof(val),		\
		      offsetof(typeof(*lst), memb),	\
		      offsetof(typeof(*lst), next),	\
		      cast(void**, &lst))

#define clear_list(list, free)			\
	({					\
		typeof(list) lst = list;	\
		while (lst) {			\
			void *tmp = lst->next;	\
			free(lst);		\
			lst = tmp;		\
		}				\
		list = NULL;			\
	})

struct pending_op {
	struct patch_tp tp;
	struct pending_op *next;
	struct patch_struct *patch;
	u64 cookie;
	enum patch_op_type type;
	bool err;
};

static void drop_pending_op(struct pending_op *op)
{
	if (op->tp.insns) {
		cs_free(op->tp.insns, op->tp.insns_cnt);
	}

	xfree(op);
}

static struct pending_op *make_pending_op(void)
{
	return xmalloc(sizeof(struct pending_op));
}

static struct pending_op *to_patch   = NULL;
static struct pending_op *to_unpatch = NULL;

__public
patch_err patch_queue(u64 flags, patch_op *op)
{
	static u64 next_cookie = 0;
	struct pending_op **Q;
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
	add_to_list(pop, Q);

disasm_err:
bad_probe:
bad_op_type:
	RETURN_ERR(ret);
}

__public
patch_err patch_cancel(u64 cookie)
{
	patch_err ret;
	struct pending_op *old;

	RESET_ERR(ret, "patch_cancel(%" PRIu64 ")", cookie);

	old = del_from_list(cookie, cookie, to_patch);

	if (old) {
		goto found;
	}

	old = del_from_list(cookie, cookie, to_unpatch);

	if (old) {
		goto found;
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
			err_reset();					\
		}							\
	} while(0)

#define push_result(COOKIE, ERR)				\
	push_result_primitive(MAKE_ID(result_err), COOKIE, ERR)

	patch_err ret;
	patch_result *results;
	size_t size;
	size_t count;
	struct cds_hlist_head *map;

	err_reset();

	count   = 0;
	size    = 1;
	results = xmalloc(sizeof(patch_result) * size);

	if (!to_patch && !to_unpatch) {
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
	for_each(U, to_unpatch) {

		U->patch = find_patch(U->tp.addr, map);

		if (!U->patch){
			err_push("No patch at %p", U->tp.addr);
			push_result(U->cookie, PATCH_ENEXIST);
		} else {
			unpatch_arch(U->patch);
		}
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
	for_each(U, to_unpatch) {
		if (U->patch) {
			drop_patch(U->patch);
		}
	}

	/*
	 * 3) Allocated the memory for the new tracepoints.
	 *
	 * We do the allocation of new tracepoints after deallocation of old
	 * tracepoints for better resource management.
	 */
	for_each(P, to_patch) {
		push_result(P->cookie,
			    make_patch(&P->tp, &P->patch, map));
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
	for_each(P, to_patch) {
		if (P->patch) {
			patch_arch(P->patch);
		}
	}
	patch_end_arch();

	/* Cleanup defered operations. */
	clear_list(to_patch,   drop_pending_op);
	clear_list(to_unpatch, drop_pending_op);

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

	/* Early init of error. */
	init_err();

	RESET_ERR(ret, "patch_init(opts_cnt=%zu)", opts_cnt);

	bucket_cnt = 4096;
	buf_new(debug_paths);

	for (size_t i=0; i<opts_cnt; ++i) {

		if (PATCH_OK == patch_configure(&opts[i])) {
			continue;
		}

		switch (opts[i].what) {
		case PATCH_OPT_HASHMAP_POW2_SIZE:
			bucket_cnt = (1 << opts[i].size);
			break;
		case PATCH_OPT_DEBUG_PATH_STR:
			buf_push(debug_paths, cast(char**, &opts[i].str));
			break;
		default:
			break;
		}
	}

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
	init_or_oops(init_olx, olx_oops);
	init_or_oops(init_dwarf, dwarf_oops, debug_paths);
	init_or_oops(init_disasm, disasm_oops);
	init_or_oops(patch_init_arch, arch_oops, opts, opts_cnt);

#undef init_or_oops
	ret = PATCH_OK;

	goto out;

arch_oops:
	fini_disasm();
disasm_oops:
	fini_dwarf();
dwarf_oops:
	fini_olx();
olx_oops:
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
	patch_result *results;
	size_t results_count;

	if (!current_patches_map) {
		ret = PATCH_EINIT;
		goto not_initialized;
	}

	RESET_ERR(ret, "patch_fini()");

	ret = PATCH_OK;

	clear_list(to_patch, drop_pending_op);
	clear_list(to_unpatch, drop_pending_op);


	for (size_t i=0; i<bucket_cnt; ++i) {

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

	drop_patches_map(current_patches_map);
	current_patches_map = NULL;

	patch_drop_results(results);

	patch_fini_arch();

	(void)fini_disasm();
	(void)fini_dwarf();

	fini_olx();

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

__public
patch_err patch_generic_trampoline_size(size_t *size)
{
	if (GENERIC_TRAMPOLINE_SIZE_ARCH > 0) {
		*size = GENERIC_TRAMPOLINE_SIZE_ARCH;
		return PATCH_OK;
	}

	return PATCH_ENOTSUP;
}

__public
patch_err patch_add_generic_trampoline(uptr at)
{
	if (GENERIC_TRAMPOLINE_SIZE_ARCH > 0) {

		make_region_rwx(at, GENERIC_TRAMPOLINE_SIZE_ARCH);

		add_generic_trampoline_arch(at);

		return PATCH_OK;
	}

	return PATCH_ENOTSUP;
}

struct post_handler_info {
	patch_probe post_probe;
	uptr        k;
	uptr        caller;
	void       *user_data;
};

uintptr_t dynamic_tp_entry(struct trampoline_info *tinfo, struct patch_probe_context *ctx)
{
	struct patch_struct *p;
	uptr ret;
	patch_probe probe;
	struct olx_tls_buffers *local_olx;

	ret       = 0;
	probe     = NULL;
	local_olx = get_tls_olx();

	rcu_read_lock_bp(); {

		struct post_handler_info info;

		p = find_patch(ctx->pc, NULL);

		if (!p) {
			rcu_read_unlock_bp();
			ret = ctx->pc; /* Restart instruction. */
			goto out;
		}

		probe          = p->probe;
		ctx->user_data = p->user_data;
		ret            = cast(uptr, local_olx->execute_buf + sizeof(info));

		/*
		 * To avoid multiple thread local storages, we use a little bit
		 * of the first space in the OLX buffer TLS for storing our
		 * post probe, its continuation and the user data.
		 */
		if (p->post_probe) {

			info.post_probe = p->post_probe;
			info.k          = p->post_probe_k;
			info.caller     = ctx->pc;
			info.user_data  = p->user_data;

			memcpy(local_olx->write_buf, &info, sizeof(info));
		}

		memcpy(local_olx->write_buf + sizeof(info),
		       cast(void*, p->olx_entry.begin),
		       p->olx_entry.size);

	} rcu_read_unlock_bp();

	probe(ctx);
out:
	return ret;
}

uptr dynamic_post_tp_entry(struct patch_probe_context *ctx)
{
	struct olx_tls_buffers *local_olx;
	struct post_handler_info *info;

	local_olx = get_tls_olx();

	info = local_olx->write_buf;

	ctx->pc        = info->caller;
	ctx->user_data = info->user_data;

	info->post_probe(ctx);

	return info->k;
}
