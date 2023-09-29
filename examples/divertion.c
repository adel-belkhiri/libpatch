/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 *
 * Example on how to use the divertion execution model to do the same as
 * LD_PRELOAD but at runtime.
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <libpatch/patch.h>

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

static void (*do_foo)(void);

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

void foo(void)
{
	printf("foo!\n");
}

void bar(void)
{
	printf("bar!\n");

	do_foo();
}

int main(void)
{
	struct patch_location location = {
		.type        = PATCH_LOCATION_ADDRESS,
		.direction   = PATCH_LOCATION_FORWARD,
		.algorithm   = PATCH_LOCATION_FIRST,
		.address     = (uintptr_t)&foo,
	};

	struct patch_exec_model exec_model = {
		.type               = PATCH_EXEC_MODEL_DIVERT,
		.divertion.address  = (uintptr_t)&bar,
		.divertion.original = (uintptr_t*)&do_foo,
	};

	patch_t patch;

	ensure_patch(patch_init, NULL, 0);

	ensure_patch(patch_make,
		     &location,
		     &exec_model,
		     PATCH_ABI_OS,
		     PATCH_DISABLED,
		     &patch,
		     NULL);

	ensure_patch(patch_enable, patch);

	(void) patch_commit();

	(void) patch_dump(PATCH_DUMP_EVERYTHING,
			  STDOUT_FILENO,
			  PATCH_DUMP_FMT_TEXT);

	foo();

	ensure_patch(patch_fini);

	foo();

	return EXIT_SUCCESS;
}
