/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "core/api.h"
#include "core/const.h"
#include "core/dwarf.h"
#include "core/disasm.h"
#include "core/olx.h"
#include "core/patch.h"
#include "core/trampoline.h"

static patch_status dump_everything(FILE *fp)
{
	dump_const(fp);
	dump_disasm(fp);
	dump_dwarf(fp);
	dump_global(fp);
	dump_olx(fp);
	dump_wxe(fp);
	dump_patch(fp);
	dump_trampoline(fp);

	return PATCH_OK;
}

__public
patch_status patch_dump(u64 systems, int fd)
{
	API_ENTRY(api_ret);
	FILE *fp;

	if (fd < 0) {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "invalid file descriptor",
				     "#:descriptor %d", fd);
		goto out;
	}

	fd = dup(fd);

	if (fd < 0) {
		api_ret = push_error(PATCH_ERR_SYS,
				     "failed to dup file descriptor",
				     "#:descriptor %d #:error %s",
				     fd, strerror(errno));
		goto out;
	}

	fp = fdopen(fd, "w");

	if (!fp) {
		api_ret = push_error(PATCH_ERR_SYS,
				     "failed to fdopen() descriptor",
				     "#:fd %d",
				     fd);
		goto out;

	}

#define MAYBE_DUMP(system, dump_system) if (system & systems) dump_system(fp)

	MAYBE_DUMP(PATCH_DUMP_CONST, dump_const);
	MAYBE_DUMP(PATCH_DUMP_DISASM, dump_disasm);
	MAYBE_DUMP(PATCH_DUMP_DWARF, dump_dwarf);
	MAYBE_DUMP(PATCH_DUMP_GLOBAL, dump_global);
	MAYBE_DUMP(PATCH_DUMP_OLX, dump_olx);
	MAYBE_DUMP(PATCH_DUMP_WXE, dump_wxe);
	MAYBE_DUMP(PATCH_DUMP_PATCH, dump_patch);
	MAYBE_DUMP(PATCH_DUMP_TRAMPOLINE, dump_trampoline);

#undef MAYBE_DUMP

	fclose(fp);

	api_ret = PATCH_OK;
out:
	API_EXIT(api_ret);
}
