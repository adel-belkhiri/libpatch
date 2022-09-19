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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

static inline _Bool streq(const char *A, const char *B)
{
	return 0 == strcmp(A, B);
}

static void not_a_leaf(void)
{

}

static uint64_t powmod(uint64_t b, uint64_t e, uint64_t m)
{
	uint64_t c;

	c = 1;
	for(size_t i=0; i<e; ++i) {
		c = (c * b) % m;
		not_a_leaf();
		asm volatile("":::"memory");
	}

	return c;

}

/* From uftrace. */
#define NSEC_PER_SEC  1000000000
static uint64_t gettime(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

static void empty_probe(struct patch_probe_context *ctx, bool ret_or_probe)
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

static double run_benchmark(size_t loop)
{
	uint64_t start, end;
	uint64_t avg;
	uint64_t acc;

	acc = 0;

	for (size_t i=0; i<loop; ++i) {

		uint64_t b, e, m, r;

		b = i % 128;
		e = b + 1;
		m = b + 2;

		start = gettime();
		r = powmod(b, e, m);
		end = gettime();
		acc += end - start;
	}

	return acc / (double)loop;
}

static bool libpatch_initialized = false;

static void init_libpatch(uint64_t flags)
{
	patch_op op = {
		.type            = PATCH_OP_INSTALL,
		.probe           = mcount,
		.addr.patch_addr = (uintptr_t)&powmod,
	};

	patch_result *results;
	size_t results_cnt;
	bool expected;
	bool do_init;

	if (PATCH_FENTRY & flags) {
		op.probe = mcount;
	} else {
		op.probe = empty_probe;
	}

	expected = false;

	do_init = __atomic_compare_exchange_n(&libpatch_initialized,
					      &expected,
					      true,
					      false,
					      __ATOMIC_SEQ_CST,
					      __ATOMIC_SEQ_CST);

	if (do_init) {
		ensure_patch(patch_init, NULL, 0);
		ensure_patch(patch_queue, flags, &op);
		ensure_patch(patch_commit, &results, &results_cnt);
		ensure_patch(patch_drop_results, results, results_cnt);
	}
}

static void fini_libpatch(void)
{
	bool do_fini;
	bool expected;

	expected = true;

	do_fini = __atomic_compare_exchange_n(&libpatch_initialized,
					      &expected,
					      false,
					      false,
					      __ATOMIC_SEQ_CST,
					      __ATOMIC_SEQ_CST);

	if (do_fini) {
		ensure_patch(patch_fini);
	}
}

static void usage(const char *prog)
{
	printf("Usage: %s LOOP THREAD TYPE\n", prog);
	exit(EXIT_FAILURE);
}

struct thread_result {
	pthread_t          th;
	size_t             loop;
	pthread_barrier_t *barrier;
	double             time;
};

static void *do_benchmark(void *th_result_raw)
{
	struct thread_result *th_result;

	th_result = th_result_raw;

	pthread_barrier_wait(th_result->barrier);
	th_result->time = run_benchmark(th_result->loop);
	pthread_barrier_wait(th_result->barrier);

	return NULL;
}

int main (int argc, char *argv[])
{
	size_t loop;
	long N_thread;
	pthread_barrier_t barrier;
	struct thread_result *th_results;
	double avg;
	char *type;

	switch (argc) {
	default:
		usage(argv[0]);
		break;
	case 4:
		loop     = atoll(argv[1]);
		N_thread = atol(argv[2]);
		type     = argv[3];
		break;
	}

	th_results = calloc(N_thread, sizeof(struct thread_result));

	pthread_barrier_init(&barrier, NULL, N_thread + 1);

	for (size_t i=0; i<N_thread; ++i) {
		th_results[i].loop    = loop;
		th_results[i].barrier = &barrier;
		pthread_create(&th_results[i].th, NULL,
			       do_benchmark,
			       &th_results[i]);
	}

	/* Start base */
	if (streq("base", type)) {
		pthread_barrier_wait(&barrier);
		pthread_barrier_wait(&barrier);
	} else if (streq("patch", type)) {
		init_libpatch(0);
		pthread_barrier_wait(&barrier);
		pthread_barrier_wait(&barrier);
		fini_libpatch();
	} else if (streq("patch-ret", type)) {
		init_libpatch(PATCH_FENTRY);
		pthread_barrier_wait(&barrier);
		pthread_barrier_wait(&barrier);
		fini_libpatch();
	} else {
		fprintf(stderr, "Unknown type %s\n", type);
		return EXIT_FAILURE;
	}

	avg = 0.0f;
	for (size_t i=0; i<N_thread; ++i) {
		avg += th_results[i].time;
	}
	printf("%g\n", avg / N_thread);

	return EXIT_SUCCESS;
}
