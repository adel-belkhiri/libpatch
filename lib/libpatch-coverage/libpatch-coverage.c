/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>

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

#define ensure_patch_or_nop(FN, ARGS...)		\
	({						\
		patch_status status = FN(ARGS);		\
		switch (status) {			\
		default:				\
			die("%s:%d " #FN "(): %d",	\
			    __FILE__, __LINE__,		\
			    status);			\
		case PATCH_OK:				\
		case PATCH_NOP:				\
			break;				\
		}					\
		status;					\
	})

static void dummy_probe(struct patch_exec_context *ctx, u8 post_or_ret)
{
	(void) ctx;
	(void) post_or_ret;
}

__attribute__((constructor))
static void init(void)
{
	enum patch_coverage_format fmt;
	const char *output_path;
	const char *fmt_str;
	const char *module;
	int output;
	struct patch_option options[] = {
		{
			.type       = PATCH_OPT_DEBUG_PATH,
			.debug_path = getenv("LIBPATCH_COVERAGE_DEBUG_PATH"),
		},
	};

	module = getenv("LIBPATCH_COVERAGE_MODULE");

	if (!module) {
		die("no module defined");
	}

	output_path  = getenv("LIBPATCH_COVERAGE_OUTPUT");
	output       = open(output_path, O_WRONLY | O_CREAT, 0644);

	if (output < 0) {
		die("open(%s): %m", output_path);
	}

	fmt_str = getenv("LIBPATCH_COVERAGE_FORMAT");

	if (!fmt_str) {
		die("no format provided");
	}

	if (streq(fmt_str, "json")) {
		fmt = PATCH_COVERAGE_JSON;
	} else if (streq(fmt_str, "sexp")) {
		fmt = PATCH_COVERAGE_SEXP;
	} else {
		die("format not supported: %s", fmt_str);
	}


	ensure_patch(patch_init, options, array_size(options));

	patch_status status = ensure_patch_or_nop(patch_coverage,
						  module, output, fmt);

	ensure_patch(patch_fini);

	/* Could not find the module.  Maybe in the child if any?. */
	if (PATCH_NOP == status) {
		return;
	}

	fflush(NULL);
	_Exit(0);
}
