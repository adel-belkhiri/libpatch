/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Copyright (c) 2025 Olivier Dion <odion@efficios.com>
 *
 * This test checks that the AROUND execution model works on indirect register
 * based jump of the form, e.g.: jmp *%rax, call *%rax.
 *
 * The test works as follow.  Two pointers to the function `fail' is stored in
 * two local variables, which are set to used the registers `rax' and `rbx'.
 * The `fail' function exit the program with an error code of `EXIT_FAILURE'.
 *
 * The goal of the test is to call the `okay' function so that the program exits
 * with a code of `EXIT_SUCCESS'.
 *
 * Do to so, the `patch_target' is patched.  That target is a indirect branch
 * that use the the value in the `rax' register.  The pre-probe will change the
 * value stored in `rax' so that it is the `intermediate' function.  That
 * function in turns will branch to wathever is found in the register `rbx'.
 * This is where the post-probe will change the value in the `rbx' register to
 * to the address of the `okay' procedure.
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

__attribute__((noinline, used))
static void okay(void)
{
	_Exit(EXIT_SUCCESS);
}

__attribute__((noinline))
static void fail(void)
{
	_Exit(EXIT_FAILURE);
}

__attribute__((noinline, used))
static void intermediate(void)
{
	asm volatile ("jmp *%rbx\n\t");
}

static void probe(struct patch_exec_context *ctx, u8 ret)
{
	if (ret == 0) {
		ensure(ctx->general_purpose_registers[PATCH_X86_64_RAX] ==
		       cast(uptr, &fail));
		ensure(ctx->general_purpose_registers[PATCH_X86_64_RBX] ==
		       cast(uptr, &fail));
		ctx->general_purpose_registers[PATCH_X86_64_RAX] =
			cast(patch_reg, &intermediate);
	} else {
		ensure(ctx->general_purpose_registers[PATCH_X86_64_RAX] ==
		       cast(uptr, &intermediate));
		ensure(ctx->general_purpose_registers[PATCH_X86_64_RBX] ==
		       cast(uptr, &fail));
		ctx->general_purpose_registers[PATCH_X86_64_RBX] =
			cast(patch_reg, &okay);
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
		.probe.user_data         = NULL,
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

	asm volatile ("leaq %a[fail], %%rax\n\t"
		      "leaq %a[fail], %%rbx\n\t"
		      :
		      : [fail] "p" (fail)
		      : "rax", "rbx");

patch_target:
	/* Must be a jump *%rax or call *%rax. */
	asm volatile (TEST_BRANCH_INSN "\n\t"
		      "xor %rax, %rax\n\t"
		      "mov (%rax), %rax\n\t");
	__builtin_unreachable();
	return EXIT_FAILURE;
}
