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

#include <gum/gum.h>

#include "benchmark/io.h"

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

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

static void mcount_entry(GumInvocationContext *context, gpointer user_data)
{
	(void)context;
	(void)user_data;
}

static void mcount_exit(GumInvocationContext *context, gpointer user_data)
{
	(void)context;
	(void)user_data;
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

		(void)r;
	}
	end = gettime();

	return (end - start) / (double)loop;
}

__attribute__((noreturn))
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

static GumInterceptor *interceptor;
static GumInvocationListener *listener;

static void init_frida_gum(bool ret)
{
	gum_init_embedded();

	interceptor = gum_interceptor_obtain();

	if (ret) {
		listener = gum_make_call_listener(mcount_entry, mcount_exit,
						  NULL, NULL);
	} else {
		listener = gum_make_probe_listener(mcount_entry, NULL, NULL);
	}

	gum_interceptor_begin_transaction(interceptor);
	gum_interceptor_attach(interceptor, (gpointer)powmod, listener, NULL,
			       GUM_ATTACH_FLAGS_NONE);
	gum_interceptor_end_transaction(interceptor);
}

static void fini_frida_gum(void)
{
	gum_interceptor_detach(interceptor, listener);
	g_object_unref(listener);
	g_object_unref(interceptor);
	gum_deinit_embedded();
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

	/* Start base */
	if (streq("base", type)) {
	} else if (streq("frida-gum", type)) {
		init_frida_gum(false);
	} else if (streq("frida-gum-ret", type)) {
		init_frida_gum(true);
	} else {
		fprintf(stderr, "Unknown type %s\n", type);
		return EXIT_FAILURE;
	}

	threads = calloc(N_thread, sizeof(pthread_t));

	pthread_barrier_init(&barrier, NULL, N_thread + 1);
	for (long i=0; i<N_thread; ++i) {
		pthread_create(&threads[i], NULL, do_benchmark, &barrier);
	}
	pthread_barrier_wait(&barrier);

	avg = 0.0f;
	for (long i=0; i<N_thread; ++i) {
		void *result;
		pthread_join(threads[i], &result);
		avg += *(double*)result;
		free(result);
	}

	if (!streq("base", type)) {
		fini_frida_gum();
	}

	if (!getenv("QUIET")) {
		printf("%g\n", avg / N_thread);
	}

	return EXIT_SUCCESS;
}
