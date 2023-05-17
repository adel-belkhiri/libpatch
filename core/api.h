/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/api.h - Macros for API entrypoints.
 */
#ifndef LIBPATCH_CORE_API_H
#define LIBPATCH_CORE_API_H

#include "core/global.h"
#include "core/last-error.h"
#include "core/log.h"
#include "core/patch.h"

#define API_ENTRY(var)						\
	reset_error();						\
	tracef("entry: %s()", __func__);			\
	patch_status var = PATCH_BUG;				\
	if (!library_initialized) {				\
		var = push_error(PATCH_ERR_INIT,		\
				 "library is not initialized",	\
				 NULL);				\
		API_EXIT(var);					\
	}

#define	API_EXIT(var)				\
	({					\
		tracef("exit: %s() -> %d",	\
		       __func__,		\
		       var);			\
		assert(var > PATCH_BUG);	\
		return var;			\
	})

#define ENSURE_NOT_NULL(arg, ret, ret_val, oops)	\
	if (NULL == arg) {				\
		ret = push_error(ret_val,		\
				 "argument is null",	\
				 STR(arg));		\
		goto oops;				\
	}

/*
 * Ensure that HANDLE is a valid patch handle.  If valid, set the corresponding
 * patch in PATCH.  Otherwise, set RET to PATCH_ERR_BAD_REF and goto LABEL.
 */
#define ENSURE_PATCH_HANDLE(HANDLE, PATCH, RET, LABEL)			\
	({								\
		if (NULL == (PATCH = handle_to_patch(HANDLE))) {	\
			RET = push_error(PATCH_ERR_BAD_REF,		\
					 "invalid patch handle",	\
					 "#:handle %" PRIu64,		\
					 HANDLE);			\
			goto LABEL;					\
		}							\
	})


#endif
