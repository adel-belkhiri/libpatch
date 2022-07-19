/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * Testing indirect call.
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <libpatch/patch.h>

static void probe(struct patch_probe_context *ctx);
extern void func(void (*fn)(void));

#define die()						\
	({						\
		fputs(patch_error_string(), stderr);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)		\
	({					\
		if (PATCH_OK != FN(ARGS)) {	\
			die();			\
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
		.addr.insn_offset = 0,
		.probe            = probe,
		.user_data        = &exit_value
	};

	/*
	 * Configure nothing.
	 */
	ensure_patch(patch_init, NULL, 0);

	do {
		ensure_patch(patch_queue, 0, &op);

		++op.addr.insn_offset;

		patch_commit(&results, &results_count);

		ensure_patch(patch_drop_results, results);

	} while (results_count > 0);
}

static void probe(struct patch_probe_context *ctx)
{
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

	return exit_value == 1 ? EXIT_SUCCESS : EXIT_FAILURE;
}
