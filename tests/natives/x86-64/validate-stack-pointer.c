/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Copyright (c) 2025 Olivier Dion <odion@efficios.com>
 *
 * This test checks that the AROUND execution model works on indirect memory
 * based branch of the form, e.g.: jmp *(%rax), call *(%rax).
 *
 * The test works as follow.  A pointer to the function
 * `ensure_probe_called_twice' is pushed onto the stack and an indirect
 * branch is done on the top of the stack: e.g. jmp *(%rsp).
 *
 * This might looks weird, but it actually test a corner case of the OLX buffer
 * when using the register pointer as the base register for memory access.
 *
 * The goal of the test is to ensure that both pre and post probes are called
 * and that some conditions are met.
 */


#ifndef _GNU_SOURCE
#  define _GNU_SOURCE
#endif

#include <stdlib.h>
#include <stdio.h>

#include <libpatch/patch.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		fflush(stderr);				\
		_Exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (unlikely(PATCH_OK != status)) {	\
			die(#FN "(): %d", status);	\
		}					\
	})

#define ensure(cond)				\
	if (!(cond))				\
		die("failed assertion: " #cond)

static void probe(struct patch_exec_context *ctx, u8 post)
{
	(void) post;

	ensure(ctx->stack_pointer == cast(patch_reg, ctx->user_data));
}

static void setup_patch(uptr patch_target,
			enum patch_exec_model_type type,
			void **stack_pointer)
{
	struct patch_location location = {
		.type      = PATCH_LOCATION_ADDRESS,
		.algorithm = PATCH_LOCATION_FIRST,
		.address   = patch_target,
	};

	struct patch_exec_model exec_model = {
		.type                    = type,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.procedure         = &probe,
		.probe.user_data         = cast(void *, stack_pointer),
	};

	patch_t patch;

	ensure_patch(patch_init, NULL, 0);
	ensure_patch(patch_make,
		     &location,
		     &exec_model,
		     NULL,
		     &patch,
		     NULL);
	ensure_patch(patch_enable, patch);
	ensure_patch(patch_commit);
}

cattr_optnone
static void do_test(enum patch_exec_model_type type)
{
	__label__ patch_target;
	void **stack_pointer;

	asm volatile ("mov %%rsp, %[stack_pointer]\n\t"
		      : [stack_pointer] "=r" (stack_pointer));

	setup_patch(cast(uptr, &&patch_target),
		    type,
		    stack_pointer);

patch_target:
	ENSURE_PATCHABLE;

	ensure_patch(patch_fini);
}

int main(void)
{
	do_test(PATCH_EXEC_MODEL_PROBE);
	do_test(PATCH_EXEC_MODEL_PROBE_AROUND);

	/*
	 * FIXME: Support full VM ops for dwarf so we can calculate the CFA
	 * value all the time.  That or just have sframe ..
	 */
#if 0
	do_test(PATCH_EXEC_MODEL_PROBE_RETURN);
#endif

	return EXIT_SUCCESS;
}
