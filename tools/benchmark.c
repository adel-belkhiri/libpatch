/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#define _GNU_SOURCE
#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <pthread.h>

#include <libpatch/patch.h>

#define array_size(arr) ((sizeof(arr) / sizeof(arr[0])))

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

extern int main (int argc, char *argv[]);

static inline _Bool streq(const char *A, const char *B)
{
	return 0 == strcmp(A, B);
}

__attribute__((optimize("O0")))
static uint64_t powmod(uint64_t b, uint64_t e, uint64_t m)
{
	uint64_t c;

	c = 1;
	for(size_t i=0; i<e; ++i) {
		c = (c * b) % m;
	}

	return c;
}

/* From uftrace. */
#define NSEC_PER_SEC  1000000000UL
static uint64_t gettime(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

void empty_probe(struct patch_probe_context *ctx, bool ret_or_probe)
{
	(void)ctx;
	(void)ret_or_probe;
}

static void mcount_entry(struct patch_probe_context *ctx)
{
	(void)ctx;
}

static void mcount_exit(struct patch_probe_context *ctx)
{
	(void)ctx;
}

static void mcount(struct patch_probe_context *ctx, bool post)
{
	if (post) {
		mcount_exit(ctx);
	} else {
		mcount_entry(ctx);
	}
}

__attribute__((optimize("O0")))
static double do_run_benchmark(size_t loop, size_t n)
{
	uint64_t start, end;

	if (n < 128) {
		return do_run_benchmark(loop, n + 1);
	}

	start = gettime();
	for (size_t i=0; i<loop; ++i) {

		uint64_t b, r;

		b = i % 128;

		r = powmod(b, b + 1, b + 2);
	}
	end = gettime();

	return (end - start) / (double)loop;
}

static double run_benchmark(size_t loop)
{
	return do_run_benchmark(loop, 0);
}

#ifndef WITHOUT_PATCH

static void init_libpatch(uint64_t flags)
{
	patch_op op = {
		.type            = PATCH_OP_INSTALL,
		.probe           = mcount,
		.addr.patch_addr = (uintptr_t)&powmod,
	};

	patch_result *results;
	size_t results_cnt;

	if (PATCH_FENTRY & flags) {
		op.probe = mcount;
	} else {
		op.probe = empty_probe;
	}

	ensure_patch(patch_init, NULL, 0);
	ensure_patch(patch_queue, flags, &op);
	ensure_patch(patch_commit, &results, &results_cnt);
	ensure_patch(patch_drop_results, results, results_cnt);

}

static pthread_t spammer;
static bool spam;

static uint64_t timespec_to_ns(const struct timespec *spec)
{
	return NSEC_PER_SEC * spec->tv_sec + spec->tv_nsec;
}

static uint64_t time_ns(void)
{
	struct timespec spec;

	clock_gettime(CLOCK_REALTIME, &spec);

	return timespec_to_ns(&spec);
}

static void *spam_libpatch(void *nil)
{
	(void)nil;

	patch_op op = {
		.type            = PATCH_OP_INSTALL,
		.probe           = empty_probe,
		.addr.patch_addr = (uintptr_t)&main,
	};

	char **symbols;
	size_t symbols_cnt;
	size_t symbols_len;
	patch_result *results;
	size_t results_cnt;
	size_t max_functions;
	char *spam_count;
	int oldstate;
	uint64_t then_ns, threshold_ns;
	char *threshold;

	symbols_cnt = 0;
	symbols_len = 16;

	symbols = calloc(symbols_len, sizeof(char*));

	spam_count = getenv("BENCHMARK_SPAM_COUNT");
	threshold  = getenv("BENCHMARK_SPAM_DELAY");

	assert(spam_count);
	assert(threshold);

	max_functions = atoll(spam_count);
	threshold_ns  = atoll(threshold);

	for (size_t i=0; i<max_functions; ++i) {

		char *func = malloc(32);

		if (symbols_cnt == symbols_len) {
			symbols_len *= 2;
			symbols = realloc(symbols, symbols_len * sizeof(char*));
		}

		snprintf(func, 32, "dummy_%d", i);

		symbols[symbols_cnt++] = func;
	}

	ensure_patch(patch_init, NULL, 0);

	then_ns = time_ns();

	while (__atomic_load_n(&spam, __ATOMIC_RELAXED)) {

		patch_result *results;
		size_t results_cnt;
		struct timespec now;
		uint64_t now_ns;

		now_ns = time_ns();

		if ((now_ns - then_ns) < threshold_ns) {
			continue;
		}

		for (size_t i=0; i<symbols_cnt; ++i) {
			op.addr.func_sym    = symbols[i];
			op.addr.insn_offset = 0;
			ensure_patch(patch_queue, 0, &op);
		}

		patch_commit(&results, &results_cnt);
		patch_drop_results(results, results_cnt);
		patch_uninstall_all();
		patch_gc(PATCH_GC_ALL, PATCH_GC_PFLOW_SYNC);

		then_ns = now_ns;
	}

	ensure_patch(patch_fini);

	return NULL;
}

static void spawn_spammer(void)
{
	__atomic_store_n(&spam, true, __ATOMIC_RELAXED);
	pthread_create(&spammer, NULL, spam_libpatch, NULL);
}

static void kill_spammer(void)
{
	__atomic_store_n(&spam, false, __ATOMIC_RELAXED);
	pthread_join(spammer, NULL);
}

#endif

static void usage(const char *prog)
{
	printf("Usage: %s TYPE LOOP THREAD\n", prog);
	exit(EXIT_FAILURE);
}

static size_t loop;

static void *do_benchmark(void *barrier)
{
	double *result;

	result = malloc(sizeof(double));

	pthread_barrier_wait(barrier);
	*result = run_benchmark(loop);

	return result;
}

int main (int argc, char *argv[])
{
	long N_thread;
	pthread_barrier_t barrier;
	pthread_t *threads;
	double avg;
	char *type;
#ifndef WITHOUT_PATCH
	bool has_spammer = false;
#endif
	switch (argc) {
	default:
		usage(argv[0]);
		break;
	case 4:
		type     = argv[1];
		loop     = atoll(argv[2]);
		N_thread = atol(argv[3]);
		break;
	}

	threads = calloc(sizeof(pthread_t), N_thread);

	pthread_barrier_init(&barrier, NULL, N_thread + 1);
	for (size_t i=0; i<N_thread; ++i) {
		pthread_create(&threads[i], NULL, do_benchmark, &barrier);
	}

	/* Start base */
	if (streq("base", type)) {
		pthread_barrier_wait(&barrier);
#ifndef WITHOUT_PATCH
	} else if (streq("patch", type)) {
		init_libpatch(0);
		pthread_barrier_wait(&barrier);
	} else if (streq("patch-ret", type)) {
		init_libpatch(PATCH_FENTRY);
		pthread_barrier_wait(&barrier);
	} else if (streq("patch-toggle", type)) {
		pthread_barrier_wait(&barrier);
		spawn_spammer();
		has_spammer = true;
#endif
	} else {
		fprintf(stderr, "Unknown type %s\n", type);
		return EXIT_FAILURE;
	}

	avg = 0.0f;
	for (size_t i=0; i<N_thread; ++i) {
		void *result;
		pthread_join(threads[i], &result);
		avg += *(double*)result;
	}
#ifndef WITHOUT_PATCH
	if (has_spammer) {
		kill_spammer();
	}
#endif
	if (!getenv("QUIET")) {
		printf("%g\n", avg / N_thread);
	}

	return EXIT_SUCCESS;
}

#include "dummy.h"
