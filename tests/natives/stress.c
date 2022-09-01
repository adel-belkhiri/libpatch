/*
 * SPDX-License-Identifier: MIT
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
#include <unistd.h>

#include <pthread.h>

#include <libpatch/patch.h>

static void probe(struct patch_probe_context *ctx, bool ret);
extern int func(int x);

#define die(FMT, ARGS...)						\
	({								\
		fprintf(stderr,						\
			FMT ": %s", patch_error_string(), ##ARGS);	\
		exit(EXIT_FAILURE);					\
	})

#define ensure_patch(FN, ARGS...)		\
	({					\
		if (PATCH_OK != FN(ARGS)) {	\
			die(#FN);		\
		}				\
	})

#define array_size(ARR) ((sizeof(ARR)) / (sizeof(ARR[0])))

static void install_probe(void)
{
	patch_result *results;
	size_t results_count;
	patch_err err;
	patch_op op = {
		.type           = PATCH_OP_INSTALL,
		.addr.func_sym = "identity",
		.probe          = probe
	};

	ensure_patch(patch_queue, PATCH_FENTRY, &op);

	patch_commit(&results, &results_count);

	if (results_count > 0) {
		puts(results[0].details);
		exit(EXIT_FAILURE);
	}

	ensure_patch(patch_drop_results, results, results_count);
}

static void uninstall_probe(void)
{
	ensure_patch(patch_uninstall_all);
//	ensure_patch(patch_gc);
}

static void probe(struct patch_probe_context *ctx, bool ret)
{
	(void)ctx;
	(void)ret;
}

int identity(int x)
{
	return x;
}

static bool run = true;

static void *worker(void *nil)
{
	(void)nil;

	int x;

	pthread_detach(pthread_self());

	x = random();

	while (__atomic_load_n(&run, __ATOMIC_RELAXED)) {
		assert(x == identity(x));

	}

	return NULL;
}

static void on_sigusr1(int sig, siginfo_t *info, void *ucontext)
{
	(void)sig;
	(void)info;
	(void)ucontext;

	sched_yield();
}

static void setup_signal()
{
	struct sigaction act;
	sigset_t sa_mask;

	sigprocmask(SIG_SETMASK, NULL, &sa_mask);

	act.sa_sigaction = on_sigusr1;
	act.sa_flags     = SA_SIGINFO;
	act.sa_mask      = sa_mask;

	assert(0 == sigaction(SIGUSR1, &act, NULL));
}

static void spam(void)
{
	pid_t ppid;

	ppid = getppid();

	while (0 == kill(ppid, SIGUSR1))
		;
}

static void spawn_signal_spammer(void)
{
	sigset_t set;

	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);

	sigprocmask(SIG_BLOCK, &set, NULL);

	switch (fork()) {
	case -1:
		fprintf(stderr, "Can't fork spammer\n");
		exit(EXIT_FAILURE);
	case 0:
		spam();
		exit(EXIT_SUCCESS);
	}
}

int main(void)
{
	long ncpu;
	pthread_t *threads;
	const patch_opt opts[] = {
	};

	setup_signal();

	ncpu    = sysconf(_SC_NPROCESSORS_ONLN);
	threads = calloc(ncpu - 1, sizeof(pthread_t));

	assert(ncpu >= 2);

	printf("PID: %d\n", getpid()); fflush(NULL);

	__atomic_store_n(&run, true, __ATOMIC_RELAXED);
	for (size_t i=0; i<ncpu-1; ++i) {
		pthread_create(&threads[i], NULL, worker, NULL);
	}

	spawn_signal_spammer();

	ensure_patch(patch_init, opts, array_size(opts));

	for (size_t i=0; i<500; ++i) {
		install_probe();
		uninstall_probe();
	}

//	ensure_patch(patch_fini);

	__atomic_store_n(&run, false, __ATOMIC_RELAXED);
	for (size_t i=0; i<ncpu-1; ++i) {
		pthread_join(threads[i], NULL);
	}
	printf("done!\n");

	exit(EXIT_SUCCESS);
}
