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
		exit(EXIT_FAILURE);
	}

	ensure_patch(patch_drop_results, results, results_count);
}

static void uninstall_probe(void)
{
	ensure_patch(patch_uninstall_all);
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

	x = random();

	printf("worker: %d\n", gettid());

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

static void on_segv(int sig, siginfo_t *info, void *ucontext)
{
	(void)sig;
	(void)info;
	(void)ucontext;

	printf("SEGV: %d\n", gettid());
	fflush(stdout);
	_exit(EXIT_FAILURE);
}

static void setup_signal()
{
	struct sigaction act;
	sigset_t sa_mask;

	sigprocmask(SIG_SETMASK, NULL, &sa_mask);

	act.sa_sigaction = on_sigusr1;
	act.sa_flags     = SA_SIGINFO;
	act.sa_mask      = sa_mask;

	if (0 != sigaction(SIGUSR1, &act, NULL)) {
		die("sigaction SIGUSR1: %m");
	}

	act.sa_sigaction = on_segv;
	act.sa_flags     = SA_SIGINFO;
	act.sa_mask      = sa_mask;


	if (0 != sigaction(SIGSEGV, &act, NULL)) {
		die("sigaction SIGSEGV: %m");
	}
}

static pthread_t *threads;
static size_t threads_cnt;

static void *do_spammer(void *barrier)
{
	pid_t ppid;
	int r;

	ppid = getppid();

	printf("spammer: %d\n", gettid());

	while (__atomic_load_n(&run, __ATOMIC_RELAXED)) {

		pthread_t th = threads[rand() % threads_cnt];

		if (0 != pthread_kill(th, SIGUSR1)) {
			break;
		}
	}

	return NULL;
}

static pthread_t spawn_signal_spammer()
{
	sigset_t set;
	pthread_t spammer;

	pthread_create(&spammer, NULL, do_spammer, NULL);

	return spammer;
}

int main(void)
{
	long ncpu;
	const patch_opt opts[] = {
	};
	long max_loop;
	const char *max_loop_env;
	pthread_t spammer;

	max_loop_env = getenv("LIBPATCH_STRESS_MAX_LOOP");

	if (max_loop_env) {
		max_loop = atoll(max_loop_env);
	} else {
		max_loop = 5000;
	}

	setup_signal();

	ncpu        = sysconf(_SC_NPROCESSORS_ONLN);
	threads     = calloc(ncpu - 1, sizeof(pthread_t));
	threads_cnt = ncpu - 1;

	assert(ncpu >= 2);

	printf("PID: %d\n", getpid()); fflush(NULL);

	__atomic_store_n(&run, true, __ATOMIC_RELAXED);
	for (size_t i=0; i<ncpu-1; ++i) {
		pthread_create(&threads[i], NULL, worker, NULL);
	}

	spammer = spawn_signal_spammer();

	ensure_patch(patch_init, opts, array_size(opts));

	for (size_t i=0; i<max_loop; ++i) {
		install_probe();
		uninstall_probe();
		patch_gc(PATCH_GC_PFLOW, 0);
	}

	ensure_patch(patch_fini);

	__atomic_store_n(&run, false, __ATOMIC_RELAXED);
	pthread_join(spammer, NULL);

	for (size_t i=0; i<ncpu-1; ++i) {
		pthread_join(threads[i], NULL);
	}
	printf("done!\n");

	exit(EXIT_SUCCESS);
}
