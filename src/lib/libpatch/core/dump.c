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

cattr_public
patch_status patch_dump(u64 systems, int out, enum patch_dump_fmt fmt)
{
	API_ENTRY(api_ret);
	FILE *fp;
	int fd;

	switch (fmt) {
	case PATCH_DUMP_FMT_TEXT:
		break;
	default:
		api_ret = push_error(PATCH_ERR_NOT_SUP,
				     "dump format is not supported",
				     "#:format %d", fmt);
		goto out;
	}

	if (out < 0) {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "invalid file descriptor",
				     "#:descriptor %d", out);
		goto out;
	}

	fd = dup(out);

	if (fd < 0) {
		api_ret = push_error(PATCH_ERR_SYS,
				     "failed to dup file descriptor",
				     "#:descriptor %d #:error %s",
				     out, strerror(errno));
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

cattr_public
patch_status patch_dump_to_file(u64 systems, const char *path, enum patch_dump_fmt fmt)
{
	API_ENTRY(api_ret);
	FILE *fp;

	if (!path) {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "argument is NULL",
				     "#:argument path");
		goto out;
	}

	fp = fopen(path, "w");

	if (!fp) {
		api_ret = push_error(PATCH_ERR_SYS,
				     "faile to call fopen()",
				     "#:path %s #:error %d",
				     path, errno);
		goto out;
	}

	api_ret = patch_dump(systems, fileno(fp), fmt);

	(void) fclose(fp);
out:
	API_EXIT(api_ret);

}
