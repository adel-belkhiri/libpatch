/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <urcu/urcu-bp.h>

#include "core/internal.h"
#include "mem/alloc.h"
#include "utils/list.h"
#include "utils/vhash.h"
#include "utils/page.h"

static hash_t  *patches_map      = NULL;
static vhash_t *fast_patches_map = NULL;

static struct patch_struct *find_patch(hash_t *table, uptr at)
{
	return find_hash(table, at);
}

static inline struct patch_struct_mini *
search_patch(size_t key, size_t *keys,
	     size_t count, struct patch_struct_mini *patches)
{
	size_t lo, hi;

	lo = 0;
	hi = count;

	while (lo < hi) {

		size_t mid = (lo + hi) / 2;
		size_t k = keys[mid];

		if (k < key) {
			lo = mid + 1;
		} else if (k > key) {
			hi = mid;
		} else {
			return &patches[mid];
		}
	}

	return NULL;
}

static struct patch_struct_mini *vfind_patch(uptr at)
{
	size_t *keys;
	size_t count;
	struct patch_struct_mini *patches;
	vhash_t *vhash;

	vhash = rcu_dereference(fast_patches_map);

	find_vhash_row(vhash, at, &keys, cast(void**, &patches), &count);

	return search_patch(at, keys, count, patches);
}

static void drop_patch_immediate(struct patch_struct *patch)
{
	drop_patch_arch(patch);
	drop_patch_insn(patch);
}

static patch_err make_patch(hash_t *table, struct patch_tp *tp)
{
	size_t region_total_size;
	patch_err ret;
	struct patch_struct patch = { 0 };

	INIT_ERR(ret);

	INIT_LIST_HEAD(&patch.node);

	patch.probe            = tp->probe;
	patch.user_data        = tp->user_data;
	patch.orig_insns_count = 0;

	ret = make_patch_arch(tp, &patch);

	if (PATCH_OK != ret) {
		drop_patch_immediate(&patch);
		goto arch_fail;
	}

	if (patch.orig_insns_count == 0) {
		goto cant_patch;
	}

	for (size_t i=0; i<patch.orig_insns_count; ++i) {
		if (find_patch(table, patch.orig_insns[i].address)) {
			ret = PATCH_EEXIST;
			drop_patch_immediate(&patch);
			goto patch_overlap;
		}
	}

	region_total_size = 0;

	for (size_t i=0; i<patch.orig_insns_count; ++i) {
		region_total_size += patch.orig_insns[0].size;
	}

	if (make_region_rwx(patch.orig_insns[0].address, region_total_size)) {
		ret = PATCH_ESYS;
		drop_patch_immediate(&patch);
		goto bad_mem_protection;
	}

	for_each_orig_patch_insn(i, &patch) {
		put_unique_hash(table,
				cast(size_t, patch.orig_insns[i].address),
				&patch);
	}

patch_overlap:
bad_mem_protection:
cant_patch:
arch_fail:
	RETURN_ERR(ret);
}

__notnull
static int drop_patch(hash_t *table, struct patch_tp *tp)
{
	struct patch_struct *p = find_patch(table, tp->addr);
	u64 to_remove[MAX_REGION_INSN];
	size_t to_remove_cnt;

	to_remove_cnt = p->orig_insns_count;

	drop_patch_immediate(p);

	for (size_t i=0; i<to_remove_cnt; ++i) {
		to_remove[i] = p->orig_insns[i].address;
	}

	for (size_t i=0; i<to_remove_cnt; ++i) {
		del_hash(table, to_remove[i]);
	}

	return 0;
}

/**
 * find_mini_patch() - Find tracepoint informations.
 *
 * @addr: Start address of the probe region.
 * @psm:  Filled tracepoint information.
 *
 * Return: %true if @psm was filled, otherwise %false.
 */
bool find_mini_patch(uptr addr, struct patch_struct_mini *psm)
{
	bool ret;
	struct patch_struct_mini *p;

	ret = false;

	rcu_read_lock_bp();

	if ((p = vfind_patch(addr))) {

		*psm = *p;
		ret  = true;
	}

	rcu_read_unlock_bp();

	return ret;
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
	size_t insns_cnt;
	size_t func_insn_offset;
	size_t addr;

	INIT_ERR(ret);

	switch (op->type) {
	case PATCH_OP_INSTALL:
		Q   = &to_patch;
		break;
	case PATCH_OP_UNINSTALL:
		Q   = &to_unpatch;
		break;
	default:
		ret = PATCH_EINVAL;
		goto bad_op_type;
	}

	switch (op->addr.type) {
	case PATCH_ADDR_FSYMA:
		addr = op->addr.fsyma.addr;
		ret  = disasm_fsyma(op->addr.fsyma.func_sym,
				    op->addr.fsyma.addr,
				    &func_insn_offset,
				    &insns, &insns_cnt);
		break;

	case PATCH_ADDR_FSYMI:
		func_insn_offset = op->addr.fsymi.insn_offset;
		ret = disasm_fsymi(op->addr.fsymi.func_sym,
				   op->addr.fsymi.insn_offset,
				   &addr, &insns, &insns_cnt);
		break;
	case PATCH_ADDR_FADDRA:
		addr = op->addr.faddra.addr;
		ret  = disasm_faddra(op->addr.faddra.func_addr,
				     op->addr.faddra.addr,
				     &func_insn_offset,
				     &insns, &insns_cnt);
		break;
	default:
		ret = PATCH_EINVAL;
		goto bad_addr_type;
	}

	if (PATCH_OK != ret) {
		goto disasm_err;
	}

	pop = make_pending_op();

	pop->type         = op->type;
	pop->tp.probe     = op->probe;
	pop->tp.user_data = op->user_data;
	pop->tp.addr      = addr;
	pop->tp.func_off  = func_insn_offset;
	pop->tp.insns_cnt = insns_cnt;
	pop->tp.insns     = insns;
	pop->err          = false;

	pop->cookie = op->cookie = next_cookie++;
	add_to_list(pop, Q);

disasm_err:
bad_addr_type:
bad_op_type:
	RETURN_ERR(ret);
}

__public
patch_err patch_cancel(u64 cookie)
{
	patch_err ret;
	struct pending_op *old;

	old = del_from_list(cookie, cookie, to_patch);

	if (old) {
		goto found;
	}

	old = del_from_list(cookie, cookie, to_unpatch);

	if (old) {
		goto found;
	}

	ret = PATCH_EINVAL;

	goto nope;
found:
	ret = PATCH_OK;
	drop_pending_op(old);
nope:
	RETURN_ERR(ret);
}

static void copy_mini_patch(void *helement, void *velement)
{
	struct patch_struct_mini *pm = velement;
	struct patch_struct *p       = helement;

	pm->user_data = p->user_data;
	pm->probe     = p->probe;
	pm->olx_entry = p->olx_entry;
}

static void synchronize_maps(hash_t *table)
{
	hash_t  *htable, *old_htable;
	vhash_t *vtable, *old_vtable;

	htable = copy_hash(table);
	vtable = hash_to_vhash(table, sizeof(struct patch_struct_mini),
			       copy_mini_patch);

	old_htable = patches_map;
	old_vtable = fast_patches_map;

	rcu_assign_pointer(patches_map, htable);
	rcu_assign_pointer(fast_patches_map, vtable);

	synchronize_rcu_bp();

	drop_hash(old_htable);
	drop_vhash(old_vtable);
}

__public
patch_err patch_commit(patch_result **presults, size_t *pcount)
{
#define push_result(COOKIE, ERR)					\
	if ((ERR)) {							\
		patch_result *result;					\
		if (count == size) {					\
			size *= size;					\
			results = xrealloc(results,			\
					   sizeof(*result) * size);	\
		}							\
		result = &results[count++];				\
		result->cookie = (COOKIE);				\
		result->reason = (ERR);					\
	}

	hash_t *table;
	patch_err ret;
	patch_result *results;
	size_t size;
	size_t count;

	INIT_ERR(ret);

	count   = 0;
	size    = 1;
	results = xmalloc(sizeof(patch_result) * size);

	if (!to_patch && !to_unpatch) {
		ret = PATCH_OK;
		goto no_op;
	}

	table = copy_hash(patches_map);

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
		struct patch_struct *patch;

		patch = find_patch(table, U->tp.addr);

		if (!patch){
			push_result(U->cookie, PATCH_ENEXIST);
			U->err = true;
		} else {
			unpatch_arch(patch);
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
		if (!U->err) {
			drop_patch(table, &U->tp);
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
			    make_patch(table, &P->tp));
	}

	/*
	 * 4) Synchronize the read-only table.
	 */
	synchronize_maps(table);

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

		struct patch_struct *patch;

		patch = find_patch(table, P->tp.addr);

		if (patch) {
			patch_arch(patch);
		}

	}
	patch_end_arch();

	/* Cleanup defered operations. */
	clear_list(to_patch,   drop_pending_op);
	clear_list(to_unpatch, drop_pending_op);

	drop_hash(table);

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
}

__public
patch_err patch_drop_results(patch_result *results)
{
	xfree(results);

	return PATCH_OK;
}

static bool initialized = false;

csh disassembler;

__public
patch_err patch_init(const patch_opt *opts, size_t opts_cnt)
{
	patch_err ret;
	size_t hash_size;
	cs_err err;

	INIT_ERR(ret);

	hash_size = 4096;

	for (size_t i=0; i<opts_cnt; ++i) {

		if (PATCH_OK == patch_configure(&opts[i])) {
			continue;
		}

		switch (opts[i].what) {
		case PATCH_OPT_HASHMAP_POW2_SIZE:
			hash_size = (1 << opts[i].size);
			break;
		default:
			break;
		}
	}

	patches_map = make_hash(hash_size, sizeof(struct patch_struct));

	err = cs_open(DISASSEMBLER_ARCH, DISASSEMBLER_MODE, &disassembler);

	if (err) {
		ret = PATCH_EDISASM;
		goto capstone_oops;
	}

	err = (cs_option(disassembler, CS_OPT_DETAIL, CS_OPT_ON) |
	       cs_option(disassembler, CS_OPT_SYNTAX, CS_OPT_SYNTAX_ATT));

	if (err) {
		ret = PATCH_EDISASM;
		goto capstone_option_oops;
	}

	if (PATCH_OK != patch_init_arch()) {
		goto arch_oops;
	}

	initialized = true;
	ret         = PATCH_OK;

	goto okay;

arch_oops:
capstone_option_oops:
	cs_close(&disassembler);
capstone_oops:
okay:
	RETURN_ERR(ret);
}

static void remove_patches(void *closure, size_t count, size_t *keys, void **elements)
{
	(void)closure;
	(void)elements;

	for (size_t i=0; i<count; ++i) {

		struct pending_op *pop;

		pop = make_pending_op();

		pop->type    = PATCH_OP_UNINSTALL;
		pop->tp.addr = keys[i];
		pop->err     = false;

		add_to_list(pop, &to_unpatch);
	}
}

__public
patch_err patch_fini(void)
{
	patch_err ret;
	patch_result *results;
	size_t results_count;

	INIT_ERR(ret);

	ret = PATCH_OK;

	if (!initialized) {
		ret = PATCH_EFINI;
		goto not_initialized;
	}

	clear_list(to_patch, drop_pending_op);
	clear_list(to_unpatch, drop_pending_op);

	if (fast_patches_map) {
		vhash_for_each(fast_patches_map, NULL, remove_patches);
	}

	if (PATCH_OK != patch_commit(&results, &results_count)) {
		ret = PATCH_EFINI;
	}

	patch_drop_results(results);

	patch_fini_arch();

	if (CS_ERR_OK != cs_close(&disassembler)) {
		ret = PATCH_EFINI;
	}

	initialized = false;

not_initialized:
	RETURN_ERR(ret);
}

__public
patch_err patch_configure(const patch_opt *opt)
{
	patch_err ret;

	INIT_ERR(ret);

	ret = PATCH_OK;

	switch (opt->what) {
	case PATCH_OPT_PANIC_HOOK:
		panic_hook = opt->ptr;
		break;
	default:
		ret = PATCH_ECONF;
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

uintptr_t dynamic_tp_entry(struct patch_probe_context *ctx)
{
	struct patch_struct_mini p;
	bool ret;

	ret = find_mini_patch(ctx->pc, &p);

	assert(ret);

	ctx->user_data = p.user_data;

	p.probe(ctx);

	return p.olx_entry;
}
