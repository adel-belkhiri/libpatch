/*
 * SPDX-License-Identifier: MIT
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
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <libpatch/patch.h>

static void probe(struct patch_exec_context *ctx, u8 ret);
extern int func(int x);

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)					\
	({								\
		patch_status err = FN(ARGS);				\
		if (PATCH_OK != err) {					\
			fprintf(stderr, "error in " #FN "():\n");	\
			print_libpatch_error();				\
			exit(EXIT_FAILURE);				\
		}							\
	})

static int exit_value = 0;

static void print_libpatch_error(void)
{
	patch_status status;
	struct patch_error err, *perr;

	status = patch_last_error(&err);

	if (PATCH_OK == status) {
		return;
	}

	for (perr=&err; perr; perr=perr->next) {
		fprintf(stderr,
			"#:code %d #:origin %s #:irritant %s #:message %s\n",
			perr->code, perr->origin, perr->irritant, perr->message);
	}
}

static void install_probe(void)
{
	const struct patch_option options[] = {
		{
			.type       = PATCH_OPT_ENABLE_WXE,
			.enable_wxe = 0,
		},
	};

	struct patch_location location = {
		.type        = PATCH_LOCATION_RANGE,
		.direction   = PATCH_LOCATION_FORWARD,
		.algorithm   = PATCH_LOCATION_FIRST,
		.range.lower = (uintptr_t)&func,
		.range.upper = 0,
	};

	struct patch_exec_model exec_model = {
		.type                    = PATCH_EXEC_MODEL_PROBE_AROUND,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.user_data         = &exit_value,
		.probe.procedure         = &probe,
	};

	patch_t patch;

	ensure_patch(patch_init, options, array_size(options));

	ensure_patch(patch_make,
		     &location,
		     &exec_model,
		     PATCH_ABI_OS,
		     PATCH_DISABLED,
		     0,
		     &patch,
		     NULL);

	ensure_patch(patch_enable, patch);

	(void) patch_commit();

	/*
	 * (void) patch_dump(PATCH_DUMP_EVERYTHING,
	 * 		  STDOUT_FILENO,
	 * 		  PATCH_DUMP_FMT_TEXT);
	 */
}

static void probe(struct patch_exec_context *ctx, u8 post)
{
	int *e;

	if (post) {
		printf("post-probe: x=%d\n",
		       (int)ctx->general_purpose_registers[PATCH_X86_64_RDI]);

	} else {
		printf("probe: x=%d\n",
		       (int)ctx->general_purpose_registers[PATCH_X86_64_RDI]);
	}

	e = ctx->user_data;

	(*e)++;
}

__attribute__((noinline))
int func(int x)
{
	printf("func: x=%d\n", x);
	return x;
}

int main(void)
{
	int x;

	x = random();

	install_probe();

	printf("main: x=%d\n", x);

	assert(x == func(x));

	(void) patch_fini();

	assert(x == func(x));

	/* Two because of function entry and exit! */
	return exit_value == 2 ? EXIT_SUCCESS : EXIT_FAILURE;
}
