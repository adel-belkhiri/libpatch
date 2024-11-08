/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE
#endif

#include <assert.h>
#include <elf.h>
#include <link.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <dlfcn.h>

#include <pthread.h>

#include <libpatch/patch.h>

static void probe(struct patch_exec_context *ctx, u8 ret);
extern int func(int x);

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (PATCH_OK != status) {		\
			die(#FN "(): %d", status);	\
		}					\
	})


#define COUNT 4

static int values[2 * COUNT];
static size_t value_index = 0;

static void reset_values(void)
{
	memset(values, '\0', sizeof(values));
	value_index = 0;
}

static void ensure_values(int expected[2 * COUNT])
{
	for (size_t i=0; i<array_size(values); ++i) {
		if (expected[i] != values[i]) {
			printf("Values differ at %ld.\n"
			       "Got [%d %d %d %d %d %d %d %d]\n"
			       "But expected [%d %d %d %d %d %d %d %d].\n",
			       i,
			       values[0], values[1], values[2], values[3],
			       values[4], values[5], values[6], values[7],
			       expected[0], expected[1], expected[2], expected[3],
			       expected[4], expected[5], expected[6], expected[7]);
			exit(EXIT_FAILURE);
		}
	}
}

void nothing(void)
{
	asm volatile ("" ::: "memory");
}

cattr_noinline cattr_noreturn
void f5(void)
{
	ENSURE_PATCHABLE;
	int expected[2 * COUNT] = { 4, 5, 0, 0, 0, 0, 0};
	ensure_values(expected);
	ensure_patch(patch_fini);
	exit(EXIT_SUCCESS);
}

cattr_noinline
void f4(void)
{
	ENSURE_PATCHABLE;
	f5();
	__builtin_unreachable();
}

cattr_noinline
int f3(void)
{
	ENSURE_PATCHABLE;
	nothing();
	return 0;
}

cattr_noinline
int f2(void)
{
	ENSURE_PATCHABLE;
	nothing();
	return f3();
}

cattr_noinline
int f1(void)
{
	ENSURE_PATCHABLE;
	nothing();
	return f2();
}

cattr_noinline
int f0(void)
{
	ENSURE_PATCHABLE;
	nothing();
	return f1();
}

static void install_probes(void)
{
	void *functions[] = { f0, f1, f2, f3, f4, f5 };

	ensure_patch(patch_init, NULL, 0);

	for(size_t i=0; i<array_size(functions); ++i)  {

		struct patch_location location = {
			.type        = PATCH_LOCATION_RANGE,
			.direction   = PATCH_LOCATION_FORWARD,
			.algorithm   = PATCH_LOCATION_FIRST,
			.range.lower = cast(uptr, functions[i]),
			.range.upper = 0,
		};

		struct patch_exec_model exec_model = {
			.type                    = PATCH_EXEC_MODEL_PROBE_RETURN,
			.probe.read_registers    = 0,
			.probe.write_registers   = 0,
			.probe.clobber_registers = PATCH_REGS_ALL,
			.probe.procedure         = &probe,
			.probe.user_data         = cast(void*, i),
		};

		patch_t patch;

		ensure_patch(patch_make,
			     &location,
			     &exec_model,
			     NULL,
			     &patch,
			     NULL);

		ensure_patch(patch_enable, patch);
	}

	(void) patch_commit();

	(void) patch_dump(PATCH_DUMP_PATCH,
			  STDOUT_FILENO,
			  PATCH_DUMP_FMT_TEXT);
}

static void probe(struct patch_exec_context *ctx, u8 ret)
{
	(void)ret;

	values[value_index++] = cast(long, ctx->user_data);
}

int main(void)
{
	int zeroes[2 * COUNT] = { 0 };
	int f0123[2 * COUNT]  = { 0, 1, 2, 3, 3, 2, 1, 0};

	install_probes();

	reset_values();
	ensure_values(zeroes);

	f0();

	ensure_values(f0123);

	reset_values();
	f4();

	return 0;
}
