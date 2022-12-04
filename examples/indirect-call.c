/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * Testing indirect call.
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <libpatch/patch.h>

static void probe(struct patch_probe_context *ctx, bool ret_or_post);
extern void func(void (*fn)(void));

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)		\
	({					\
		patch_err err = FN(ARGS);	\
		if (PATCH_OK != err) {		\
			die(#FN "(): %d", err); \
		}				\
	})

static int exit_value = 0;

static void install_probe(void)
{
	patch_result *results;
	size_t results_count;
	patch_err err;
	patch_op op = {
		.type             = PATCH_OP_INSTALL,
		.addr.func_sym    = "func",
		.addr.insn_offset = 1,
		.probe            = probe,
		.user_data        = &exit_value
	};

	/*
	 * Configure nothing.
	 */
	ensure_patch(patch_init, NULL, 0);

	ensure_patch(patch_queue, PATCH_POST_PROBE, &op);
	ensure_patch(patch_commit, &results, &results_count);
	ensure_patch(patch_drop_results, results, results_count);
}

static void probe(struct patch_probe_context *ctx, bool ret_or_post)
{
	(void)ret_or_post;

	int *e;

	e = ctx->user_data;

	(*e)++;
}

void func(void (*fn)(void))
{
	fn();
}

static void bar(void)
{
	printf("bar!\n");
}

int main(void)
{
	install_probe();

	func(&bar);

	assert(PATCH_OK == patch_fini());

	func(&bar);

	return exit_value == 2 ? EXIT_SUCCESS : EXIT_FAILURE;
}
