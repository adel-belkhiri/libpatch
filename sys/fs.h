/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_SYS_FS_H
#define LIBPATCH_SYS_FS_H

#include <stdio.h>

#include <libpatch/patch.h>

extern patch_status open_stream(const char *restrict file,
				const char *restrict mode,
				FILE **fpp);

#endif	/* LIBPATCH_SYS_FS_H */
