/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/last-error.c - patch_last_error(3) implementation.
 */
#ifndef LIBPATCH_CORE_LAST_ERROR_H
#define LIBPATCH_CORE_LAST_ERROR_H

#include <libpatch/patch.h>

extern void reset_error(void);

extern struct patch_error *acquire_error(void);

__attribute__((__format__(printf, 4, 5)))
extern patch_status push_error(patch_status code,
			       const char *origin,
			       const char *message,
			       const char *irritant_fmt,
			       ...);
#define push_error(code, message, irritant, ARGS...)		\
	push_error(code,					\
		   __FILE__ ":" STR(__LINE__),			\
		   message,					\
		   irritant,					\
		   ##ARGS)


#endif
