/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#define _GNU_SOURCE
#include <assert.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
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
static double run_benchmark(size_t loop)
{
	uint64_t start, end;

	start = gettime();
	for (size_t i=0; i<loop; ++i) {

		uint64_t b, r;

		b = i % 128;

		r = powmod(b, b + 1, b + 2);
	}
	end = gettime();

	return (end - start) / (double)loop;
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

static void quick_gdb_collect_return(void)
{
	void *h = dlopen("libinproctrace.so", RTLD_NOW);
	void **gdb_collect;
	int fd;

	if (!h) {
		return;
	}

	gdb_collect = dlsym(h, "gdb_collect");

	fd = open("/proc/self/mem", O_RDWR);

	if (gdb_collect) {
		char payload[] = { 0xc3 }; /* ret*/
		lseek(fd, (off_t)gdb_collect, SEEK_SET);
		write(fd, payload, sizeof(payload));
	}

	close(fd);
	dlclose(h);
}

int main (int argc, char *argv[])
{
	long N_thread;
	pthread_barrier_t barrier;
	pthread_t *threads;
	double avg;
	char *type;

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

	quick_gdb_collect_return();

	threads = calloc(sizeof(pthread_t), N_thread);

	pthread_barrier_init(&barrier, NULL, N_thread + 1);
	for (size_t i=0; i<N_thread; ++i) {
		pthread_create(&threads[i], NULL, do_benchmark, &barrier);
	}

	/* Start base */
	if (streq("base", type)) {
		pthread_barrier_wait(&barrier);
	}
#ifndef WITHOUT_PATCH
	else if (streq("patch", type)) {
		init_libpatch(0);
		pthread_barrier_wait(&barrier);
	} else if (streq("patch-ret", type)) {
		init_libpatch(PATCH_FENTRY);
		pthread_barrier_wait(&barrier);
	}
#endif
	else {
		fprintf(stderr, "Unknown type %s\n", type);
		return EXIT_FAILURE;
	}

	avg = 0.0f;
	for (size_t i=0; i<N_thread; ++i) {
		void *result;
		pthread_join(threads[i], &result);
		avg += *(double*)result;
	}

	if (!getenv("QUIET")) {
		printf("%g\n", avg / N_thread);
	}

	return EXIT_SUCCESS;
}
