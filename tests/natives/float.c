/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#define _GNU_SOURCE

#include <assert.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <pthread.h>

#include <libpatch/patch.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (unlikely(PATCH_OK != status)) {	\
			die(#FN "(): %d", status);	\
		}					\
	})

static void probe(struct patch_exec_context *ctx, u8 ret)
{
	(void) ctx;
	(void) ret;
}

float sum_float(float f0, float f1, float f2, float f3, float f4, float f5, float f6, float f7, float f8, float f9)
{
	ENSURE_PATCHABLE;
	return f0 + f1 + f2 + f3 + f4 + f5 + f6 + f7 + f8 + f9;
}

int sum_int(int i0, int i1, int i2, int i3, int i4, int i5, int i6, int i7, int i8, int i9)
{
	return i0 + i1 + i2 + i3 + i4 + i5 + i6 + i7 + i8 + i9;
}

__optnone
int main(void)
{
	struct patch_location location = {
		.type        = PATCH_LOCATION_RANGE,
		.direction   = PATCH_LOCATION_FORWARD,
		.algorithm   = PATCH_LOCATION_FIRST,
		.range.lower = cast(uptr, &sum_float),
		.range.upper = 0,
	};

	struct patch_exec_model exec_model = {
		.type                    = PATCH_EXEC_MODEL_PROBE,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.procedure         = &probe,
	};

	patch_t patch;

	ensure_patch(patch_init, NULL, 0);

	if (sum_int(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) !=
	    sum_float(1, 2, 3, 4, 5, 6, 7, 8, 9, 10)) {
		return EXIT_FAILURE;
	}

	ensure_patch(patch_make,
		     &location,
		     &exec_model,
		     PATCH_ABI_OS,
		     PATCH_DISABLED,
		     0,
		     &patch,
		     NULL);

	ensure_patch(patch_enable, patch);
	ensure_patch(patch_commit);

	if (sum_int(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) !=
	    sum_float(1, 2, 3, 4, 5, 6, 7, 8, 9, 10)) {
		return EXIT_FAILURE;
	}

	ensure_patch(patch_fini);

	return EXIT_SUCCESS;
}
