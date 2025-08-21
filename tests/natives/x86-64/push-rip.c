/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Copyright (c) 2025 Olivier Dion <odion@efficios.com>
 *
 * This test checks that the `push DISP(%rip)' instruction is correctly
 * relocated in the OLX buffer.
 *
 * The test works by pushing a magic value on the stack with a `push DISP(%rip)'
 * instruction at the patch target.  This value is popped just afterward to make
 * the program not faulty.
 *
 * The check is done in the post-probe, where the value at the top of the stack
 * pointer should be equal to the magic value, which is passed as the user data.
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
	if (post){
		patch_reg *sp = cast(patch_reg *, ctx->stack_pointer);
		patch_reg magic_value = *sp;

		ensure(magic_value == cast(patch_reg, ctx->user_data));
	}
}

static void setup_patch(uptr patch_target,
			enum patch_exec_model_type type,
			uint64_t magic_value)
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
		.probe.user_data         = cast(void *, magic_value),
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
	static uint64_t magic_value = 0xdeadbeef5a5a5a5a;

	setup_patch(cast(uptr, &&patch_target),
		    type,
		    magic_value);

patch_target:
	asm volatile ("push %[value]\n\t"
		      "lea 8(%%rsp), %%rsp\n\t"
		      :
		      : [value] "m" (magic_value));

	ensure_patch(patch_fini);
}

int main(void)
{
	do_test(PATCH_EXEC_MODEL_PROBE_AROUND);

	return EXIT_SUCCESS;
}
