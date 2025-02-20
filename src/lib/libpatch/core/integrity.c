/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * integrity.c - patch_integrity(3) implementation.
 */

#include <fnmatch.h>

#include "core/api.h"
#include "core/attr.h"
#include "core/dwarf.h"
#include "core/last-error.h"
#include "utils/buf.h"

static void empty_probe(struct patch_exec_context *ctx, u8 ret)
{
	(void) ctx;
	(void) ret;
}

static void instrument_function_at(struct dfunc *dfunc, size_t k,
				   enum patch_exec_model_type type)
{
	struct patch_exec_model exec_model = {
		.type                    = type,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = 0,
		.probe.procedure         = cast(void*, empty_probe),
	};

	struct patch_struct *patch;

	(void) patch;

	(void) make_patch(k,
			  dfunc,
			  &exec_model,
			  &default_attr,
			  &patch);
}

static patch_status function_integrity(struct dw_module *mod, struct dw_function *fn)
{
	patch_status status;
	struct dfunc *dfunc;

	status = disasm_func(mod->name,
			     fn->sym,
			     fn->addr,
			     fn->size,
			     &dfunc);

	if (unlikely(PATCH_OK != status)) {
		return push_error(status,
				  "failed to disassembled function",
				  "#:module %s #:function %s",
				  mod->name, fn->sym);
	}

	/*
	 * _start is kind of weird!  It it not respecting the ABI IIRC
	 * and thus we can not instrument it without breaking the
	 * program.
	 */
	if (streq(fn->sym, "_start")) {
		return PATCH_OK;
	}

	/*
	 *
	 *
	 */
	if (streq(fn->sym, "syscall")) {
		return PATCH_OK;
	}

	/*
	 * __errno_location is called within the handler.  Thus we can not
	 * instrument it.
	 */
	if (0 == fnmatch("*errno_location*", fn->sym, 0)) {
		return PATCH_OK;
	}

	/*
	 * This is the caller of the signal handler, we can not patch it.
	 */
	if (0 == fnmatch("*restore_rt*", fn->sym, 0)) {
		return PATCH_OK;
	}

	/*
	 * ret_handler_C can call mmap(2), pthread_mutex_init(3p),
	 * pthread_setspecific(3p), pthread_mutex_lock(3p),
	 * pthread_mutex_unlock(3p).
	 */
	if (0 == fnmatch("*mmap*", fn->sym, 0)) {
		return PATCH_OK;
	}

	/*
	 * Most of the functions problematic with blocking signals is due to
	 * glibc making a direct syscall of sigprocmask when creating a new
	 * thread.
	 */
	if (0 == fnmatch("*thread*", fn->sym, 0)) {
		return PATCH_OK;
	}

	for (size_t k=0; k<dfunc->insns_count; ++k) {
		instrument_function_at(dfunc, k,
				       PATCH_EXEC_MODEL_PROBE_AROUND);
	}

	return PATCH_OK;
}

static patch_status module_integrity(struct dw_module *mod)
{
	patch_status ret = PATCH_OK;
	struct dw_function **fn;

	buf_for_each(fn, mod->functions) {

		ret = function_integrity(mod, *fn);

		if (PATCH_OK != ret) {
			break;
		}
	}

	return ret;
}

cattr_public
patch_status patch_integrity(const char *module)
{
	API_ENTRY(api_ret);
	struct dw_module *mod;

	mod = dwarf_find_module(module);

	if(!mod) {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "could not find default module",
				     NULL);
		goto out;
	}

	api_ret = module_integrity(mod);

	api_ret = PATCH_OK;
out:
	API_EXIT(api_ret);
}
