/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * make.c - patch_make(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/const.h"
#include "core/disasm.h"
#include "core/dwarf.h"
#include "core/gc.h"
#include "core/global.h"
#include "core/olx.h"
#include "core/trampoline.h"
#include "core/wxe.h"

#include "utils/buf.h"

/* Arch specific. */
extern patch_status arch_get_divert_candidate(const struct dfunc *dfunc, size_t *candidates);

__notnull
static uptr function_head(const struct dfunc *dfunc)
{
	return dfunc->insns[0].address;
}

__notnull
static uptr function_tail(const struct dfunc *dfunc)
{
	return function_head(dfunc) + dfunc->size;
}

__notnull
static inline void swap_candidates(size_t *A, size_t *B)
{
	size_t tmp = *A;
	*A         = *B;
	*B         = tmp;
}

__notnull
static void reverse_candidates(size_t *const candidates, size_t candidates_count)
{
	size_t lo, hi;

	lo = 0;
	hi = candidates_count - 1;

	while (lo < hi) {
		swap_candidates(&candidates[lo], &candidates[hi]);
		++lo;
		--hi;
	}
}

__notnull
static void merge_candidates_zigzag(size_t *const A, size_t A_size,
				    size_t *const B, size_t B_size,
				    size_t **presults)
{
	uptr *results;
	size_t min,diff;
	size_t *rest;

	buf_new(results);

	if (A_size > B_size) {
		min  = B_size;
		diff = A_size - B_size;
		rest = A + B_size;
	} else if (A_size < B_size) {
		min  = A_size;
		diff = B_size - A_size;
		rest = B + A_size;
	} else {
		min  = A_size;
		diff = 0;
		rest = NULL;
	}

	for (size_t k=0; k<min; ++k) {

		size_t a = A[k];
		size_t b = B[k];

		buf_push(results, &a);
		buf_push(results, &b);
	}

	for (size_t k=0; k<diff; ++k) {

		size_t r = rest[k];

		buf_push(results, &r);
	}

	*presults = results;
}

__notnull
static patch_status resolve_function(uptr at_address, struct dfunc **pdfunc)
{
	patch_status ret = PATCH_BUG;
	uptr func_addr;
	size_t func_size;
	bool success;
	char *mod_sym, *func_sym;

	success = dwarf_resolve(at_address, &func_addr, &func_size,
				&mod_sym, &func_sym);

	if (!success) {
		ret = push_error(PATCH_ERR_LOCATION,
				 "could not resolve location",
				 "#:address %p",
				 cast(void*, at_address));
		goto out;
	}

	ret = disasm_func(mod_sym, func_sym, func_addr, func_size, pdfunc);

	if (PATCH_OK != ret) {
		goto out;
	}
out:
	return ret;
}

__notnull
static patch_status get_candidates_absolute(uptr addr,
					    struct dfunc *dfunc,
					    size_t **pcandidates)
{
	size_t *candidates;

	buf_new(candidates);

	for (size_t k=0; k<dfunc->insns_count; ++k) {
		const cs_insn *insn = &dfunc->insns[k];

		if (insn->address == addr) {
			buf_push(candidates, &k);
			*pcandidates = candidates;
			return PATCH_OK;
		}
	}

	buf_del(candidates);

	return push_error(PATCH_ERR_LOCATION,
			  "address not on instruction boundary",
			  "address: %p function: %p-%p<%s>",
			  cast(void*, addr),
			  cast(void*, function_head(dfunc)),
			  cast(void*, function_tail(dfunc)),
			  dfunc->sym);
}

__notnull
static patch_status get_candidates_range(uptr lower, uptr upper,
					 enum patch_location_direction direction,
					 struct dfunc *dfunc,
					 size_t **pcandidates)
{
	size_t *candidates;

	/* Unbounded range. */
	if (0 == upper) {
		upper = function_tail(dfunc);
	}

	if (lower >= upper) {
		return push_error(PATCH_ERR_INVAL,
				  "invalid range",
				  "%p-%p",
				  cast(void*, lower),
				  cast(void*, upper));
	}

	if ((lower < function_head(dfunc)) ||
	    (upper > function_tail(dfunc))) {
		return push_error(PATCH_ERR_LOCATION,
				  "range not a sub-region of function",
				  "range: %p-%p function: %p-%p<%s>",
				  cast(void*, lower),
				  cast(void*, upper),
				  cast(void*, function_head(dfunc)),
				  cast(void*, function_tail(dfunc)),
				  dfunc->sym);
	}

	buf_new(candidates);

	for (size_t k=0; k<dfunc->insns_count; ++k) {

		const cs_insn *insn = &dfunc->insns[k];
		uptr addr           = insn->address;

		if (addr < lower) {
			continue;
		}

		if (addr >= upper) {
			break;
		}

		buf_push(candidates, &k);
	}

	/*
	 * Sort candidates according to traversal direction.
	 */
	switch (direction) {
	case PATCH_LOCATION_FORWARD:
		break;
	case PATCH_LOCATION_BACKWARD:
		reverse_candidates(candidates, buf_cnt(candidates));
		break;
	}

	*pcandidates = candidates;

	return PATCH_OK;
}

__notnull
static patch_status get_candidates_neighbourhood(uptr lower, uptr around, uptr upper,
						 enum patch_location_direction direction,
						 struct dfunc *dfunc,
						 size_t **pcandidates)
{
	size_t *lo_candidates, *hi_candidates;
	size_t around_k;

	if (lower >= upper || around < lower || around >= upper) {
		return push_error(PATCH_ERR_INVAL,
				  "neighbourhood specification invalid",
				  "neighbourhood: %p-%p around %p",
				  cast(void*, lower),
				  cast(void*, upper),
				  cast(void*, around));
	}

	if ((lower < function_head(dfunc)) ||
	    (upper > function_tail(dfunc))) {
		return push_error(PATCH_ERR_LOCATION,
				  "neighbourhood not a sub-region of function",
				  "neighbourhood: %p-%p around %p function: %p-%p<%s>",
				  cast(void*, lower),
				  cast(void*, upper),
				  cast(void*, around),
				  cast(void*, function_head(dfunc)),
				  cast(void*, function_tail(dfunc)),
				  dfunc->sym);
	}

	buf_new(lo_candidates);
	buf_new(hi_candidates);

	/*
	 * Start by finding the around point.
	 */
	for (size_t k=0; k<dfunc->insns_count; ++k) {

		const cs_insn *insn = &dfunc->insns[k];
		uptr head           = insn->address;
		uptr tail           = head + insn->size;

		if (head <= around && around < tail) {
			switch (direction) {
			case PATCH_LOCATION_FORWARD:
				buf_push(lo_candidates, &k);
				break;
			case PATCH_LOCATION_BACKWARD:
				buf_push(hi_candidates, &k);
				break;
			}
			around_k = k;
			goto found_around_point;
		}

	}

	panic("neighbourhood specification not correctly checked");

found_around_point:
	for (size_t k=0; k<around_k; ++k) {

		const cs_insn *insn = &dfunc->insns[k];
		uptr addr           = insn->address;

		if (addr < lower) {
			continue;
		}

		if (addr >= around) {
			panic("bad logic of finding around point");
		}

		buf_push(lo_candidates, &k);
	}

	for (size_t k=around_k+1; k<dfunc->insns_count; ++k) {

		const cs_insn *insn = &dfunc->insns[k];
		uptr addr           = insn->address;

		if (addr <= around) {
			panic("bad logic of finding around point");
		}

		if (addr > upper) {
			break;
		}

		buf_push(hi_candidates, &k);
	}

	switch (direction) {
	case PATCH_LOCATION_FORWARD:
		merge_candidates_zigzag(lo_candidates, buf_cnt(lo_candidates),
					hi_candidates, buf_cnt(hi_candidates),
					pcandidates);
		break;
	case PATCH_LOCATION_BACKWARD:
		merge_candidates_zigzag(hi_candidates, buf_cnt(hi_candidates),
					lo_candidates, buf_cnt(lo_candidates),
					pcandidates);
		break;
	}

	buf_del(lo_candidates);
	buf_del(hi_candidates);

	return PATCH_OK;
}

__notnull
static patch_status get_candidates_sequence(uptr *addresses,
					    size_t addresses_count,
					    const struct dfunc *dfunc,
					    size_t **pcandidates)
{
	size_t *candidates;
	uptr fn_head, fn_tail;

	fn_head = function_head(dfunc);
	fn_tail = function_tail(dfunc);

	buf_new(candidates);

	/*
	 * Check that all addresses passed from the user are correctly aligned
	 * on instructions of the same function.
	 */
	for (size_t ka=0; ka<addresses_count; ++ka) {

		uptr try_addr = addresses[ka];
		bool aligned  = false;

		/*
		 * In same function?
		 */
		if (try_addr < fn_head || try_addr >= fn_tail) {
			return push_error(PATCH_ERR_INVAL,
					  "address not in function",
					  "address: %p function: %p-%p<%s>",
					  cast(void*, try_addr),
					  cast(void*, fn_head),
					  cast(void*, fn_tail),
					  dfunc->sym);
		}

		for (size_t ki=0; ki<dfunc->insns_count; ++ki) {

			const cs_insn *insn = &dfunc->insns[ki];
			uptr addr           = insn->address;

			/* Aligned on instruction? */
			if (addr == try_addr) {
				buf_push(candidates, &ki);
				aligned = true;
				break;
			}

			if (try_addr < addr) {
				continue;
			}

			break;
		}

		if (!aligned) {

			buf_del(candidates);

			return push_error(PATCH_ERR_INVAL,
					  "address not aligned on instruction",
					  "#:address %p #:function %p-%p<%s>",
					  cast(void*, try_addr),
					  cast(void*, fn_head),
					  cast(void*, fn_tail),
					  dfunc->sym);
		}
	}

	*pcandidates = candidates;

	return PATCH_OK;
}

__notnull
static patch_status get_divert_candidate(struct dfunc *dfunc, size_t **pcandidates)
{
	patch_status ret;
	size_t *candidates;

	buf_new(candidates);

	ret = arch_get_divert_candidate(dfunc, candidates);

	if (PATCH_OK != ret) {
		buf_del(candidates);
	} else {
		*pcandidates = candidates;
	}

	return ret;
}

__notnull
static patch_status get_candidates(const struct patch_location *location,
				   struct dfunc *dfunc,
				   size_t **pcandidates)
{
	switch (location->type) {
	case PATCH_LOCATION_ADDRESS:
		return get_candidates_absolute(location->address,
					       dfunc,
					       pcandidates);
	case PATCH_LOCATION_RANGE:
		return get_candidates_range(location->range.lower,
					    location->range.upper,
					    location->direction,
					    dfunc,
					    pcandidates);
	case PATCH_LOCATION_NEIGHBOURHOOD:
		return get_candidates_neighbourhood(location->neighbourhood.lower,
						    location->neighbourhood.around,
						    location->neighbourhood.upper,
						    location->direction,
						    dfunc,
						    pcandidates);
	case PATCH_LOCATION_SEQUENCE:
		return get_candidates_sequence(location->sequence.addresses,
					       location->sequence.count,
					       dfunc,
					       pcandidates);
	}

	panic("did not check location type properly!");
}

__notnull
static patch_status resolve_location(const struct patch_location *location,
				     struct dfunc **dfunc)
{
	switch (location->type) {
	case PATCH_LOCATION_ADDRESS:
		return resolve_function(location->address,
					dfunc);
	case PATCH_LOCATION_RANGE:
		return resolve_function(location->range.lower,
					dfunc);
	case PATCH_LOCATION_NEIGHBOURHOOD:
		return resolve_function(location->neighbourhood.around,
					dfunc);
	case PATCH_LOCATION_SEQUENCE:
		assert(location->sequence.addresses &&
		       location->sequence.count > 0);
		return resolve_function(location->sequence.addresses[0],
					dfunc);
	}

	panic("bad check of location type!");
}

__non_null(1, 2, 4)
static patch_status find_solution(const size_t *const candidates,
				  struct dfunc *dfunc,
				  enum patch_location_algorithm algorithm,
				  const struct patch_exec_model *execution_model,
				  enum patch_abi abi,
				  bool enable,
				  patch_t *patch_h,
				  struct patch_location_results *results)
{
	struct patch_location_result *location_results = NULL;

	if (results) {
		buf_new(location_results);
	}

	switch (algorithm) {
	case PATCH_LOCATION_FIRST:
		for (size_t k=0; k<buf_cnt(candidates); ++k) {

			patch_status sub_ret;
			size_t candidate;
			struct patch_struct *patch;

			reset_error();

			candidate = candidates[k];
			sub_ret   = make_patch(candidate,
					       dfunc,
					       execution_model,
					       abi,
					       enable,
					       &patch);

			if (PATCH_OK == sub_ret) {

				if (patch_h) {
					*patch_h = patch->id;
				}

				if (location_results) {
					buf_del(location_results);
				}

				reset_error();

				return PATCH_OK;
			}

			if (location_results) {
				struct patch_location_result result = {
					.candidate = dfunc->insns[candidate].address,
					.error     = acquire_error()
				};
				buf_push(location_results, &result);
			}
		}
		break;
	default:
		panic("bad check of location algorithm!");
	}

	if (location_results && results) {
		results->results = location_results;
		results->count   = buf_cnt(location_results);
	}

	reset_error();

	return push_error(PATCH_ERR_FAIL,
			  "could not find solution",
			  NULL);

}

__non_null(1, 2)
static patch_status do_patch_make(const struct patch_location *location,
				  const struct patch_exec_model *execution_model,
				  enum patch_abi abi,
				  bool enable,
				  patch_t *patch,
				  struct patch_location_results *results)
{
	patch_status ret = PATCH_BUG;
	size_t *candidates = NULL;
	struct dfunc *dfunc = NULL;

	ret = resolve_location(location, &dfunc);

	if (PATCH_OK != ret) {
		goto out;
	}

	if (PATCH_EXEC_MODEL_DIVERT == execution_model->type) {
		ret = get_divert_candidate(dfunc, &candidates);
	} else {
		ret = get_candidates(location, dfunc, &candidates);
	}

	if (PATCH_OK != ret) {
		goto out;
	}

	assert(candidates);

	if (0 == buf_cnt(candidates)) {
		ret = push_error(PATCH_ERR_LOCATION,
				 "no candidates in location",
				 NULL);
		goto drop_candidates;
	}

	ret = find_solution(candidates, dfunc,
			    location->algorithm,
			    execution_model, abi, enable,
			    patch, results);
drop_candidates:
	buf_del(candidates);
out:

	return ret;
}

__public
patch_status patch_make(const struct patch_location *location,
			const struct patch_exec_model *execution_model,
			enum patch_abi abi,
			enum patch_state default_state,
			patch_t *patch,
			struct patch_location_results *results)
{
	API_ENTRY(api_ret);
	bool enable;

	ENSURE_NOT_NULL(location, api_ret, PATCH_ERR_INVAL, out);
	ENSURE_NOT_NULL(execution_model, api_ret, PATCH_ERR_INVAL, out);
	ENSURE_NOT_NULL(patch, api_ret, PATCH_ERR_INVAL, out);

	switch (location->type) {
	case PATCH_LOCATION_ADDRESS:	   /* fall through */
	case PATCH_LOCATION_RANGE:	   /* fall through */
	case PATCH_LOCATION_NEIGHBOURHOOD: /* fall through */
		break;
	case PATCH_LOCATION_SEQUENCE:
		if (NULL == location->sequence.addresses) {
			api_ret = push_error(PATCH_ERR_INVAL,
					     "sequence of addresses is null",
					     NULL);
			goto out;
		} else if (0 == location->sequence.count) {
			api_ret = push_error(PATCH_ERR_INVAL,
					     "sequence of addresses has a length of zero",
					     NULL);
			goto out;
		}
		break;
	default:
		api_ret = push_error(PATCH_ERR_INVAL,
				     "location type not supported",
				     "%d", location->type);
		goto out;
	}

	switch (location->direction) {
	case PATCH_LOCATION_FORWARD:
	case PATCH_LOCATION_BACKWARD:
		break;
	default:
		api_ret = push_error(PATCH_ERR_INVAL,
				     "location direction not supported",
				     "%d", location->direction);
		goto out;
	}

	switch (location->algorithm) {
	case PATCH_LOCATION_FIRST:
		break;
	default:
		api_ret = push_error(PATCH_ERR_INVAL,
				     "location algorithm not supported",
				     "%d", location->algorithm);
		goto out;
	}

	switch (execution_model->type) {
	case PATCH_EXEC_MODEL_PROBE:
	case PATCH_EXEC_MODEL_PROBE_AROUND:
	case PATCH_EXEC_MODEL_PROBE_AROUND_STEP:
	case PATCH_EXEC_MODEL_PROBE_RETURN:
		if (NULL == execution_model->probe.procedure) {
			api_ret = push_error(PATCH_ERR_INVAL,
					     "probe procedure is NULL",
					     NULL);
			goto out;
		}
		break;
	case PATCH_EXEC_MODEL_DIVERT:
		if (PATCH_LOCATION_ADDRESS != location->type) {
			api_ret = push_error(PATCH_ERR_INVAL,
					     "bad location type for execution model PATCH_EXEC_MODEL_DIVERT",
					     "#:location %d",
					     location->type);
			goto out;
		}
		break;
	default:
		api_ret = push_error(PATCH_ERR_INVAL,
				     "execution model type not supported",
				     "%d", execution_model->type);
		goto out;
	}

	switch (abi) {
	case PATCH_ABI_SYSV:
		break;
	default:
		api_ret = push_error(PATCH_ERR_ABI,
				     "ABI no supported",
				     "%d", abi);
		goto out;
	}

	switch (default_state) {
	case PATCH_DISABLED:
		enable = false;
		break;
	case PATCH_ENABLED:
		enable = true;
		break;
	default:
		api_ret = push_error(PATCH_ERR_INVAL,
				     "invalid default state",
				     "#:default-state %d", default_state);
		goto out;
	}

	api_ret = do_patch_make(location, execution_model, abi, enable,
				patch, results);
out:
	API_EXIT(api_ret);
}

__public
patch_status patch_drop_location_results(struct patch_location_results *results)
{
	API_ENTRY(api_ret);

	if (results->results) {
		buf_del(results->results);
		api_ret = PATCH_OK;
	} else {
		api_ret = PATCH_ERR_INVAL;
	}

	API_EXIT(api_ret);
}
