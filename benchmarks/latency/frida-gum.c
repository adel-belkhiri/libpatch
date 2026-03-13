/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2025 Olivier Dion <odion@efficios.com>
 */

#define _GNU_SOURCE

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

#define CLOCK		CLOCK_MONOTONIC
#define NSEC_PER_SEC	1000000000

static uint64_t gettime(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

static timer_t make_timer(void)
{
	timer_t timer;
	struct sigevent sevp;

	memset(&sevp, '\0', sizeof(sevp));

	sevp.sigev_notify = SIGEV_SIGNAL;
	sevp.sigev_signo = SIGUSR1;

	if (timer_create(CLOCK, &sevp, &timer) < 0) {
		die("timer_create(): %m");
	}

	return timer;
}

static void setup_timer(timer_t timer, long period)
{
	time_t period_s = period / NSEC_PER_SEC;
	long period_ns = period % NSEC_PER_SEC;
	struct itimerspec time_spec = {
		.it_interval = {
			.tv_sec = 0,
			.tv_nsec = 0,
		},
		.it_value = {
			.tv_sec = period_s,
			.tv_nsec = period_ns,
		},
	};

	if (0 != timer_settime(timer, 0, &time_spec, NULL)) {
		die("timer_settime(): %m");
	}
}

static void drop_timer(timer_t timer)
{
	(void) timer_delete(timer);
}

void sleep_for(time_t sec, long nsec)
{
	struct timespec spec;
	int err;

	assert(0 <= sec);
	assert(0 <= nsec && nsec < NSEC_PER_SEC);

	(void) clock_gettime(CLOCK, &spec);

	spec.tv_sec  += sec;
	spec.tv_nsec += nsec;

	if (spec.tv_nsec >= NSEC_PER_SEC) {
		spec.tv_sec  += spec.tv_nsec / NSEC_PER_SEC;
		spec.tv_nsec %= NSEC_PER_SEC;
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

static bool go = true;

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

	delay_s	 = delay_ns / NSEC_PER_SEC;
	delay_ns = delay_ns % NSEC_PER_SEC;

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

	while (__atomic_load_n(&go, __ATOMIC_SEQ_CST)) {
		detach_all();
		attach_all();

		sleep_for(delay_s, delay_ns);
	}

	return NULL;
}

static void spawn_frida_gum_thread(pthread_t *patch_thread)
{
	pthread_barrier_t barrier;

	pthread_barrier_init(&barrier, NULL, 2);

	pthread_create(patch_thread, NULL, spam_frida_gum, &barrier);
	pthread_barrier_wait(&barrier);
}

static int do_main(long long_loop, long period)
{
	size_t loop;
	timer_t timer;
	sigset_t set;
	pthread_t patch_thread;

	if (long_loop < 0) {
		die("LOOP must be positive");
	}

	if (period < 0) {
		die("WAIT_PERIOD_NS must be positive");
	}

	loop = (size_t)long_loop;

	spawn_frida_gum_thread(&patch_thread);

	timer = make_timer();

	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);

	sigprocmask(SIG_BLOCK, &set, NULL);

	for (size_t k = 0; k < loop; ++k) {
		uint64_t then, now, delay;
		then = gettime();
		setup_timer(timer, period);
	again:
		if (SIGUSR1 != sigwaitinfo(&set, NULL)) {
			if (errno == EINTR)
				goto again;
			die("sigwaitinfo(): %m");
		}
		now = gettime();
		delay = now - then;
		assert(delay >= (uint64_t)period);
		printf("%" PRIu64 "\n", delay - (uint64_t)period);
	}

	drop_timer(timer);

	__atomic_store_n(&go, false, __ATOMIC_SEQ_CST);
	pthread_join(patch_thread, NULL);

	return EXIT_SUCCESS;
}

int main(int argc, char *argv[])
{
	if (argc < 3) {
		fprintf(stderr, "Usage: %s LOOP WAIT_PERIOD_NS\n", argv[0]);
		exit(EXIT_FAILURE);
	}

	return do_main(atol(argv[1]), atol(argv[2]));
}
