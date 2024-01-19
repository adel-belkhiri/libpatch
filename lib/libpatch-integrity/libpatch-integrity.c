/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include <libpatch/patch.h>
#include <libpatch/tools.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		fflush(stderr);				\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (PATCH_OK != status) {		\
			die("%s:%d " #FN "(): %d",	\
			    __FILE__, __LINE__,		\
			    status);			\
		}					\
	})

static void dummy_probe(struct patch_exec_context *ctx, u8 post_or_ret)
{
	(void) ctx;
	(void) post_or_ret;
}

static int out;

__attribute__((constructor))
static void init(void)
{
	struct patch_option options[] = {
		{
			.type       = PATCH_OPT_DEBUG_PATH,
			.debug_path = getenv("LIBPATCH_INTEGRITY_DEBUG_PATH"),
		},
	};

	out = dup(STDOUT_FILENO);

	unsetenv("LD_PRELOAD");

	ensure_patch(patch_init, options, array_size(options));

	ensure_patch(patch_integrity, getenv("LIBPATCH_INTEGRITY_MODULE"));
}

__attribute__((destructor))
static void fini(void)
{
	/*
	 * ensure_patch(patch_dump,
	 * 	     PATCH_DUMP_PATCH,
	 * 	     out,
	 * 	     PATCH_DUMP_FMT_TEXT);
	 */

	ensure_patch(patch_fini);
}
