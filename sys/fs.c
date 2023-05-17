/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <libpatch/patch.h>

#include "core/last-error.h"
#include "sys/fs.h"

patch_status open_stream(const char *restrict file,
			 const char *restrict mode,
			 FILE **fpp)
{
	FILE *fp = fopen(file, mode);

	if (!fp) {
		return push_error(PATCH_ERR_SYS,
				  "error while opening file",
				  "#:file %s #:mode %s #:error %s",
				  file, mode, strerror(errno));
	}

	*fpp = fp;

	return PATCH_OK;
}
