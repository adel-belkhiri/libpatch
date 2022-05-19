/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * Testing post probe.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <libpatch/patch.h>

static void probe(struct patch_probe_context *ctx);
static void dummy(void);
extern void func(int x);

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
		.type           = PATCH_OP_INSTALL,
		.addr.func_sym = "func",
		.probe          = probe,
		.post_probe     = probe,
		.user_data      = &exit_value
	};

	/*
	 * Configure nothing.
	 */
	ensure_patch(patch_init, NULL, 0);

	/*
	 * We hope that 'dummy()' is of the good size.
	 * Normally, we would check the returned value of
	 * 'patch_generic_trampoline_size()' to see if its
	 * supported on the current architecture.  We would
	 * then try to find 'gsize' space for it.
	 */
	patch_add_generic_trampoline((uintptr_t)&dummy);

	ensure_patch(patch_queue, PATCH_FENTRY, &op);

	patch_commit(&results, &results_count);

	if (results_count > 0) {
		puts(results[0].details);
		exit(EXIT_FAILURE);
	}

	ensure_patch(patch_drop_results, results);
}

static void probe(struct patch_probe_context *ctx)
{
	int *e;

	printf("probe:\tx=%d\n",
	       (int)ctx->gregs[PATCH_X86_64_RDI]);

	e = ctx->user_data;

	(*e)++;
}

static void dummy(void)
{
	for (int i=0; i<random(); ++i) {
		printf("I am useless!\n");
	}

	/* This should never be called. */
	exit(EXIT_FAILURE);
}

void func(int x)
{
	printf("func:\tx=%d\n", x);
}

int main(void)
{
	int x;

	x = random();

	install_probe();

	printf("main:\tx=%d\n", x);

	func(x);

	ensure_patch(patch_fini);

	func(x);

	return exit_value == 2 ? EXIT_SUCCESS : EXIT_FAILURE;
}
