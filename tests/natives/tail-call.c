/*
 * SPDX-License-Identifier: GPL-3.0-or-later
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
#include <string.h>
#include <unistd.h>

#include <pthread.h>

#include <libpatch/patch.h>

static void probe(struct patch_probe_context *ctx, bool ret);
extern int func(int x);

#define array_size(ARR) (sizeof(ARR) / sizeof(ARR[0]))

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)		\
	({					\
		patch_err err = FN(ARGS);	\
		if (PATCH_OK != err) {		\
			die(#FN "(): %d", err); \
		}				\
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
			       "Got [%d %d %d %d]\n"
			       "But expected [%d %d %d %d].\n",
			       i,
			       values[0], values[1], values[2], values[3],
			       expected[0], expected[1], expected[2], expected[3]);
			exit(EXIT_FAILURE);
		}
	}
}

static void nothing(void)
{

}

__attribute__((optimize("O2")))
__attribute__((noreturn))
static void f5(void)
{
	int expected[2 * COUNT] = { 4, 5, 0, 0, 0, 0, 0};
	ensure_values(expected);
	exit(EXIT_SUCCESS);
}

__attribute__((optimize("O2")))
static void f4(void)
{
	nothing();
	f5();
	__builtin_unreachable();
	nothing();
}

__attribute__((optimize("O2")))
static int f3(void)
{
	nothing();
	return 0;
}

__attribute__((optimize("O2")))
static int f2(void)
{
	nothing();
	return f3();
}

__attribute__((optimize("O2")))
static int f1(void)
{
	nothing();
	return f2();
}

__attribute__((optimize("O2")))
static int f0(void)
{
	nothing();
	return f1();
}

static void install_probes(void)
{
	patch_result *results;
	size_t results_count;

	patch_op op[6] = { 0 };
	void *functions[] = { f0, f1, f2, f3, f4, f5 };

	ensure_patch(patch_init, NULL, 0);

	for(size_t i=0; i<array_size(op); ++i)  {
		op[i].type            = PATCH_OP_INSTALL;
		op[i].addr.func_sym   = NULL;
		op[i].addr.patch_addr = (uintptr_t)functions[i];
		op[i].probe           = probe;
		op[i].user_data       = (void*)i;
		ensure_patch(patch_queue, PATCH_FENTRY, &op[i]);
	}

	patch_commit(&results, &results_count);

	if (results_count > 0) {
		exit(EXIT_FAILURE);
	}

	ensure_patch(patch_drop_results, results, results_count);
}

static void uninstall_probes(void)
{
	ensure_patch(patch_fini);
}

static void probe(struct patch_probe_context *ctx, bool ret)
{
	(void)ret;

	values[value_index++] = (int)(long)ctx->user_data;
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

	uninstall_probes();

	return 0;
}
