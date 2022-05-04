/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * This is a trivial example on how to use libpatch.
 *
 * The idea is to print the value `x` of the function `func(x)` before the
 * function itself can print it.
 *
 * This example is intended to be run on x86-64 with SystemV ABI.  If you desire
 * to try it on a different system, you will need to change the register access
 * -- here RDI -- in the `probe(ctx)` function.
 *
 * On some toolchain, the example might not work.  This is a current limitation
 * of the example and the library because we're trying to add a probe at the
 * first possible instruction.  Thus, it's possible that the value of the RDI
 * register has already changed.  In the future, the library might add a flags
 * to `patch_queue()` such as `PATCH_FENTRY` to make this behavior more
 * reproducible across various toolchains.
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

static void install_probe(void)
{
	size_t gsize;
	uint64_t flags = 0;
	patch_op op = {
		.type           = PATCH_OP_INSTALL,
		.addr.func_sym = "func",
		.probe          = probe,
	};

	/*
	 * Configure nothing.
	 */
	ensure_patch(patch_init, NULL, 0);

	patch_generic_trampoline_size(&gsize);

	/*
	 * We hope that 'dummy()' is of the good size.
	 * Normally, we would check the returned value of
	 * 'patch_generic_trampoline_size()' to see if its
	 * supported on the current architecture.  We would
	 * then try to find 'gsize' space for it.
	 */
	patch_add_generic_trampoline((uintptr_t)&dummy);

	/*
	 * We will search in the first 100 instructions.
	 */
	for (size_t i=0; i<100; ++i) {

		patch_result *results;
		size_t results_count;
		patch_err err;

		op.addr.insn_offset = i;

		ensure_patch(patch_queue, flags, &op);

		err = patch_commit(&results, &results_count);

		/* Did we successfully patch this instruction? */
		if (PATCH_OK == err) {
			patch_drop_results(results);
			goto success;
		}

		for (size_t k=0; k<results_count; ++k) {
			printf("Failed to patch at <func>+%zu: %s",
			       i, results[k].details);
			fflush(NULL);
		}

		patch_drop_results(results);
	}

	fprintf(stderr, "Failed to patch function\n");
	exit(EXIT_FAILURE);
success:
	return;
}

static int exit_value = EXIT_FAILURE;

static void probe(struct patch_probe_context *ctx)
{
	printf("probe:\tx=%d\n",
	       (int)ctx->gregs[PATCH_X86_64_RDI]);

	exit_value = EXIT_SUCCESS;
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

	return exit_value;
}
