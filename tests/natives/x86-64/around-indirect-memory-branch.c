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

#ifndef TEST_BRANCH_INSN
#  error "TEST_BRANCH_INSN is not defined"
#endif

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

static bool pre_probe_called = false;
static bool post_probe_called = false;

__attribute__((noinline, used))
static void ensure_probe_called_twice(void)
{
	ensure(pre_probe_called);
	ensure(post_probe_called);
	_Exit(EXIT_SUCCESS);
}

static void probe(struct patch_exec_context *ctx, u8 post)
{
	if (post) {
		ensure(ctx->program_counter ==
		       cast(patch_reg, &ensure_probe_called_twice));
		post_probe_called = true;
	} else {
		ensure(ctx->program_counter ==
		       cast(patch_reg, ctx->user_data));
		pre_probe_called = true;
	}
}

static void setup_patch(uptr patch_target)
{
	struct patch_location location = {
		.type      = PATCH_LOCATION_ADDRESS,
		.algorithm = PATCH_LOCATION_FIRST,
		.address   = patch_target,
	};

	struct patch_exec_model exec_model = {
		.type                    = PATCH_EXEC_MODEL_PROBE_AROUND,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.procedure         = &probe,
		.probe.user_data         = cast(void *, patch_target),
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
int main(void)
{
	__label__ patch_target;

	setup_patch(cast(uptr, &&patch_target));

	asm volatile ("leaq %a[fn], %%rax\n\t"
		      "pushq %%rax\n\t"
		      :
		      : [fn] "p" (ensure_probe_called_twice)
		      : "rax");

patch_target:
	/* TEST_BRANCH_INSN must be jmp *(%rsp) or call *(%rsp) or ret. */
	asm volatile (TEST_BRANCH_INSN "\n\t"
		      "xor %rax, %rax\n\t"
		      "mov (%rax), %rax\n\t");

	__builtin_unreachable();
	return EXIT_FAILURE;
}
