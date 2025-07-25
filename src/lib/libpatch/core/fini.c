/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * fini.c - patch_fini(3) implementation.
 */

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/const.h"
#include "core/disasm.h"
#include "core/dwarf.h"
#include "core/gc.h"
#include "core/global.h"
#include "core/last-error.h"
#include "core/olx.h"
#include "core/patch.h"
#include "core/tls.h"
#include "core/trampoline.h"
#include "core/wxe.h"

extern void patch_fini_arch(void);

cattr_public
patch_status patch_fini(void)
{
	API_ENTRY(api_ret);

	if (!library_initialized) {
		api_ret = push_error(PATCH_NOP,
				     "library is not initialized",
				     NULL);
		goto not_initialized;
	}

	api_ret = PATCH_OK;

	(void) patch_drop_all();

	(void) patch_commit();

	api_ret = patch_gc(PATCH_GC_ALL, PATCH_GC_PATCH_SYNC);

	if (PATCH_OK != api_ret) {
		goto out;
	}

	patch_fini_arch();

	fini_wxe();
	fini_disasm();
	fini_dwarf();
	fini_tls();
	fini_trampoline();
	fini_olx();
	fini_gc();
	fini_global();

not_initialized:
out:
	API_EXIT(api_ret);
}
