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

/* Assuming wer're the first thing mapped. */
static void *get_base(void)
{
	FILE *maps;
	void *base;

	maps = fopen("/proc/self/maps", "r");

	if (!maps) {
		fprintf(stderr, "Could not open /proc/self/maps\n");
		return NULL;
	}

	fscanf(maps, "%p", &base);

	fclose(maps);

	return base;
}

#define TRACING(X) "/sys/kernel/debug/tracing/" X

static void init_uprobe(char type, const char *path)
{
	FILE *uprobe_events;
	FILE *events_uprobes_enable;
	FILE *tracing_on;
	void *addr;
	void *base;

	uprobe_events = fopen(TRACING("uprobe_events"), "w");

	if (!uprobe_events) {
		fprintf(stderr, "Could not open uprobe_events - %m.  Are you root?\n");
		return;
	}

	base = get_base();

	fprintf(uprobe_events,
		"%c:benchmark %s:%p\n",
		type,
		path,
		(void*)&powmod - base);

	fclose(uprobe_events);

	events_uprobes_enable = fopen(TRACING("events/uprobes/enable"), "w");

	if (!events_uprobes_enable) {
		fprintf(stderr, "Could not enable uprobe - %m.\n");
		return;
	}

	fprintf(events_uprobes_enable, "1");

	fclose(events_uprobes_enable);

	tracing_on = fopen(TRACING("tracing_on"), "w");

	if (!tracing_on) {
		fprintf(stderr, "Could not enable tracing - %m\n");
		return;
	}

	fprintf(tracing_on, "1");
	fclose(tracing_on);
}

static void fini_uprobe(void)
{
	FILE *uprobe_events;
	FILE *events_uprobes_enable;
	FILE *tracing_on;

	tracing_on = fopen(TRACING("tracing_on"), "w");

	if (!tracing_on) {
		fprintf(stderr, "Could not disable tracing - %m\n");
		return;
	}

	fprintf(tracing_on, "0");
	fclose(tracing_on);

	events_uprobes_enable = fopen(TRACING("events/uprobes/enable"), "w");

	if (!events_uprobes_enable) {
		fprintf(stderr, "Could not disable uprobe - %m\n");
		return;
	}

	fprintf(events_uprobes_enable, "0");
	fclose(events_uprobes_enable);

	uprobe_events = fopen(TRACING("uprobe_events"), "w");

	if (!uprobe_events) {
		fprintf(stderr, "Could not open uprobe_events - %m.  Are you root?\n");
		return;
	}

	fclose(uprobe_events);

}

static void usage(const char *prog)
{
	printf("Usage: %s LOOP THREAD [FILTER]\n", prog);
	exit(EXIT_FAILURE);
}

struct result {
	const char *name;
	double      time;
};

struct thread_result {
	pthread_t th;
	size_t loop;
	const char *filter;
	pthread_barrier_t *barrier;
	struct result results[5];
};

static void *do_benchmark(void *th_result_raw)
{
	struct thread_result *th_result;
	struct result *results;
	pthread_barrier_t *barrier;
	size_t loop;
	const char *filter;

	th_result = th_result_raw;

	loop   = th_result->loop;
	filter  = th_result->filter;
	barrier = th_result->barrier;
	results = th_result->results;

	pthread_barrier_wait(barrier);
	if (!filter || !strcmp(filter, "base")) {
		results[0].time = run_benchmark(loop);
	}
	pthread_barrier_wait(barrier);

	pthread_barrier_wait(barrier);
	if (!filter || !strcmp(filter, "uprobe")) {
		results[1].time = run_benchmark(loop);
	}
	pthread_barrier_wait(barrier);

	pthread_barrier_wait(barrier);
	if (!filter || !strcmp(filter, "uprobe-ret")) {
		results[2].time = run_benchmark(loop);
	}
	pthread_barrier_wait(barrier);

	pthread_barrier_wait(barrier);
	if (!filter || !strcmp(filter, "generic")) {
		results[3].time = run_benchmark(loop);
	}
	pthread_barrier_wait(barrier);

	pthread_barrier_wait(barrier);
	if (!filter || !strcmp(filter, "fentry")) {
		results[4].time = run_benchmark(loop);
	}
	pthread_barrier_wait(barrier);

	return NULL;
}

int main (int argc, char *argv[])
{
	size_t loop;
	uint64_t flags;
	uint64_t begin, end;
	char *result_fmt;
	char *filter;
	long N_thread;
	pthread_barrier_t barrier;
	struct thread_result *th_results;
	char *this_executable;
	struct result results[] = {
		{ "base" },
		{ "uprobe" },
		{ "uprobe-ret" },
		{ "generic" },
		{ "fentry" }
	};

	filter = NULL;

	switch (argc) {
	case 0:
	case 1:
	case 2:
		usage(argv[0]);
		break;
	default:
	case 4:
		filter = argv[3];
		/* fallthrough */
	case 3:
		N_thread = atol(argv[2]);
		loop     = atoll(argv[1]);
		break;
	}

	this_executable = canonicalize_file_name(argv[0]);

	th_results = calloc(N_thread, sizeof(struct thread_result));

	pthread_barrier_init(&barrier, NULL, N_thread + 1);

	for (size_t i=0; i<N_thread; ++i) {
		th_results[i].loop    = loop;
		th_results[i].filter  = filter;
		th_results[i].barrier = &barrier;
		pthread_create(&th_results[i].th, NULL,
			       do_benchmark,
			       &th_results[i]);
	}

	begin = gettime();

	/* Start base */
	pthread_barrier_wait(&barrier);
	pthread_barrier_wait(&barrier);

	/* Generic uprobe */
	init_uprobe('p', this_executable);
	run_benchmark(loop);
	pthread_barrier_wait(&barrier);
	pthread_barrier_wait(&barrier);
	fini_uprobe();

	/* Ret uprobe */
	init_uprobe('r', this_executable);
	run_benchmark(loop);
	pthread_barrier_wait(&barrier);
	pthread_barrier_wait(&barrier);
	fini_uprobe();

	/* Start generic */
	init_libpatch(0);
	pthread_barrier_wait(&barrier);
	pthread_barrier_wait(&barrier);
	fini_libpatch();

	/* Start fentry */
	init_libpatch(PATCH_FENTRY);
	pthread_barrier_wait(&barrier);
	pthread_barrier_wait(&barrier);
	fini_libpatch();

	end = gettime();

	for (size_t i=0; i<N_thread; ++i) {
		for (size_t j=0; j<array_size(results); ++j) {
			results[j].time += th_results[i].results[j].time;
		}
	}

	for (size_t j=0; j<array_size(results); ++j) {
		results[j].time /= N_thread;
	}

	printf("================================================================================\n");
	printf("loop:   %zu\n"
	       "time:   %.2f s\n"
	       "thread: %ld\n",
	       loop,
	       (double)(end - begin) / 1E9f,
	       N_thread);

	printf("--------------------------------------------------------------------------------\n");
	printf("name                time (ns)           overhead (ns)       overhead (%%)\n");
	for (size_t i=0; i<array_size(results); ++i) {

		double overhead = results[i].time - results[0].time;

		printf("%-20s%-20.2f%-20.2f%-20.2f\n",
		       results[i].name,
		       results[i].time,
		       overhead,
		       100 * overhead / results[0].time);
	}
	printf("================================================================================\n");

	free(this_executable);

	return EXIT_SUCCESS;
}
