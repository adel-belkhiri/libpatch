/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/init.c - patch_init(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/const.h"
#include "core/disasm.h"
#include "core/dwarf.h"
#include "core/gc.h"
#include "core/global.h"
#include "core/olx.h"
#include "core/tls.h"
#include "core/trampoline.h"
#include "core/wxe.h"

extern patch_status patch_init_arch(void);

__public
patch_status patch_init(const struct patch_option *options,
			size_t options_count)
{
	/*
	 * Check if initialized before setting it and before API_ENTRY() to
	 * avoid implicit API_EXIT().
	 */
	bool was_initialized = library_initialized;

	library_initialized = true;

	API_ENTRY(api_ret);

	if (was_initialized) {
		api_ret = push_error(PATCH_NOP,
				     "library already initialized",
				     NULL);
		goto out;
	}

	(void) init_global();

	if (!options) {
		goto skip_configuration;
	}

	for (size_t i=0; i<options_count; ++i) {

		if (PATCH_OK == patch_configure(&options[i])) {
			continue;
		}

		switch (options[i].type) {
		case PATCH_OPT_HASHMAP_POW2_SIZE:
			hash_table_bucket_count = (1 << options[i].size);
			break;
		case PATCH_OPT_ENABLE_WXE_BOOLEAN:
			enable_wxe = options[i].boolean;
			break;
		default:
			/* Ignore unknown options. */
			break;
		}
	}

	/*
	 * We do not care about errors of patch_configure().
	 */
	reset_error();

skip_configuration:

#define init_or_oops(func, oops, ...)					\
	({								\
		patch_status sub_system_ret = func(__VA_ARGS__);	\
									\
		if (PATCH_OK != sub_system_ret) {			\
			api_ret = push_error(sub_system_ret,		\
					     "failed to initialize"	\
					     " sub-system",		\
					     "#:sub-system %s",		\
					     STR(func));		\
			goto oops;					\
		}							\
	})

	init_or_oops(init_const, const_oops);
	init_or_oops(init_gc, gc_oops);
	init_or_oops(init_trampoline, trampoline_oops);
	init_or_oops(init_olx, olx_oops);
	init_or_oops(init_tls, tls_oops);
	init_or_oops(init_disasm, disasm_oops);
	init_or_oops(init_dwarf, dwarf_oops);
	init_or_oops(init_wxe, wxe_oops);
	init_or_oops(patch_init_arch, arch_oops);

#undef init_or_oops

	api_ret             = PATCH_OK;
	library_initialized = true;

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
	fini_global();
out:
	API_EXIT(api_ret);
}
