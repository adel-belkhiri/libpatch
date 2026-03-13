/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2025 Olivier Dion <odion@efficios.com>
 */

#define _GNU_SOURCE

#include <assert.h>
#include <errno.h>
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
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <dlfcn.h>
#include <pthread.h>

#include <gum/gum.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

static void on_enter(GumInvocationContext *context, gpointer user_data)
{
	(void)context;
	(void)user_data;
}

static void on_leave(GumInvocationContext *context, gpointer user_data)
{
	(void)context;
	(void)user_data;
}

static size_t max_stack_depth;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Winfinite-recursion"
static void *do_spin_increment(uint64_t *counter, size_t depth)
{
	/* Force huge stack frame to punish libpatch. */
	if (depth < max_stack_depth) {
		do_spin_increment(counter, depth + 1);
	}

	while (1) {
		*counter += 1;
		asm volatile ("":::"memory");
	}

	return NULL;
}
#pragma GCC diagnostic pop

static void *spin_increment(void *raw_counter)
{
	char *stack_depth;

	stack_depth = getenv("BENCHMARK_STACK_DEPTH");

	assert(stack_depth);

	max_stack_depth = atoll(stack_depth);

	return do_spin_increment(raw_counter, 0);
}

static void do_base(size_t n_threads, void *counters, size_t counter_gap)
{
	pthread_t threads[n_threads];

	assert(counters);

	for (size_t k=0; k<n_threads; ++k) {
		pthread_create(&threads[k],
			       NULL,
			       spin_increment,
			       counters + counter_gap * k);
	}
}

#define CLOCK	 CLOCK_MONOTONIC
#define MAX_NSEC 1000000000L

static void sleep_for(time_t sec, long nsec)
{
	struct timespec spec;
	int err;

	assert(0 <= sec);
	assert(0 <= nsec && nsec < MAX_NSEC);

	(void) clock_gettime(CLOCK, &spec);

	spec.tv_sec  += sec;
	spec.tv_nsec += nsec;

	if (spec.tv_nsec >= MAX_NSEC) {
		spec.tv_sec  += spec.tv_nsec / MAX_NSEC;
		spec.tv_nsec %= MAX_NSEC;
	}

	while (0 != (err = clock_nanosleep(CLOCK, TIMER_ABSTIME, &spec, NULL))) {
		assert(EINTR == err);
	}
}

static GumInterceptor *interceptor;
static GumInvocationListener *listener;
static void **addrs;
static size_t n_addrs;

static void attach_all(void)
{
	gum_interceptor_begin_transaction(interceptor);

	for (size_t i = 0; i < n_addrs; ++i) {
		gum_interceptor_attach(interceptor, addrs[i], listener,
				       NULL, GUM_ATTACH_FLAGS_NONE);
	}

	gum_interceptor_end_transaction(interceptor);
}

static void detach_all(void)
{
	gum_interceptor_begin_transaction(interceptor);
	gum_interceptor_detach(interceptor, listener);
	gum_interceptor_end_transaction(interceptor);
}

static void *spam_frida_gum(void *barrier)
{
	size_t max_functions;
	char *spam_count;
	time_t delay_s;
	uint64_t delay_ns;
	char *delay;

	spam_count = getenv("BENCHMARK_SPAM_COUNT");
	delay	   = getenv("BENCHMARK_SPAM_DELAY");

	assert(spam_count);
	assert(delay);

	max_functions = atoll(spam_count);
	delay_ns      = atoll(delay);

	delay_s	 = delay_ns / MAX_NSEC;
	delay_ns = delay_ns % MAX_NSEC;

	gum_init_embedded();

	interceptor = gum_interceptor_obtain();
	listener = gum_make_call_listener(on_enter, on_leave, NULL, NULL);

	/* Collect all addresses first. */
	n_addrs = max_functions;
	addrs = malloc(n_addrs * sizeof(void *));
	assert(addrs);

	for (size_t i = 0; i < max_functions; ++i) {
		char fn[80];

		snprintf(fn, sizeof(fn), "dummy_%zu", i);

		addrs[i] = dlsym(RTLD_DEFAULT, fn);

		assert(addrs[i]);
	}

	attach_all();

	pthread_barrier_wait(barrier);

	while (1) {
		detach_all();
		attach_all();

		sleep_for(delay_s, delay_ns);
	}

	return NULL;
}

static void do_frida_gum(size_t n_threads, void *counters, size_t counter_gap)
{
	pthread_t patch_thread;
	pthread_barrier_t barrier;

	pthread_barrier_init(&barrier, NULL, 2);

	pthread_create(&patch_thread, NULL, spam_frida_gum, &barrier);
	pthread_barrier_wait(&barrier);

	do_base(n_threads, counters, counter_gap);
}

static int do_main(char *threads, char *shm)
{
	int fd;
	long cache_l1_size, page_size, total_size;
	size_t n_threads;

	n_threads     = atoll(threads);
	fd	      = shm_open(shm, O_RDWR, 0);
	cache_l1_size = sysconf(_SC_LEVEL1_DCACHE_LINESIZE);
	page_size     = sysconf(_SC_PAGESIZE);
	total_size    = n_threads * cache_l1_size;

	total_size += pow2_padding(total_size, page_size);

	if (fd < 0) {
		die("Could not open shared memory %s", shm);
	}

	do_frida_gum(n_threads,
		     mmap(NULL,
			  total_size,
			  PROT_READ | PROT_WRITE,
			  MAP_SHARED,
			  fd,
			  0),
		     cache_l1_size);
	pause();

	return EXIT_SUCCESS;
}

int main(int argc, char *argv[])
{
	if (argc < 3) {
		fprintf(stderr, "Usage: %s THREADS SHM\n", argv[0]);
		exit(EXIT_FAILURE);
	}

	return do_main(argv[1], argv[2]);
}
