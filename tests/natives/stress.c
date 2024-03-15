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

static void probe(struct patch_exec_context *ctx, u8 ret);
static int identity(int x);

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (unlikely(PATCH_OK != status)) {	\
			die(#FN "(): %d", status);	\
		}					\
	})

static patch_t install_probe(void)
{
	struct patch_location location = {
		.type        = PATCH_LOCATION_RANGE,
		.direction   = PATCH_LOCATION_FORWARD,
		.algorithm   = PATCH_LOCATION_FIRST,
		.range.lower = cast(uptr, &identity),
		.range.upper = 0,
	};

	struct patch_exec_model exec_model = {
		.type                    = PATCH_EXEC_MODEL_PROBE_RETURN,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.procedure         = &probe,
	};

	patch_t patch;

	ensure_patch(patch_make,
		     &location,
		     &exec_model,
		     PATCH_ABI_OS,
		     PATCH_DISABLED,
		     0,
		     &patch,
		     NULL);

	(void) patch_dump(PATCH_DUMP_PATCH,
			  STDOUT_FILENO,
			  PATCH_DUMP_FMT_TEXT);

	return patch;
}

static void uninstall_probe(patch_t patch)
{
	ensure_patch(patch_drop, patch);
}

static void probe(struct patch_exec_context *ctx, u8 ret)
{
	(void) ctx;
	(void) ret;
}

__noinline
static int identity(int x)
{
	ENSURE_PATCHABLE;
	return x;
}

static bool run = true;

static void *worker(void *nil)
{
	(void)nil;

	int x, y;

	printf("worker: %d\n", gettid());

	x = random();
	while (__atomic_load_n(&run, __ATOMIC_RELAXED)) {

		__atomic_store_n(&y, identity(x), __ATOMIC_SEQ_CST);
		if (y != x) {
			abort();
		}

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

static void *do_spammer(void *nil)
{
	(void) nil;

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
	pthread_t spammer;

	pthread_create(&spammer, NULL, do_spammer, NULL);

	return spammer;
}

int main(void)
{
	long ncpu;
	long max_loop;
	const char *max_loop_env;
	pthread_t spammer;
	patch_t patch;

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
	for (long i=0; i<ncpu-1; ++i) {
		pthread_create(&threads[i], NULL, worker, NULL);
	}

	spammer = spawn_signal_spammer();

	ensure_patch(patch_init, NULL, 0);

	patch = install_probe();

	for (long i=0; i<max_loop; ++i) {
		ensure_patch(patch_enable, patch);
		(void) patch_commit();
		ensure_patch(patch_disable, patch);
		(void) patch_commit();
	}

	uninstall_probe(patch);

	ensure_patch(patch_fini);

	__atomic_store_n(&run, false, __ATOMIC_RELAXED);
	pthread_join(spammer, NULL);

	for (long i=0; i<ncpu-1; ++i) {
		pthread_join(threads[i], NULL);
	}
	printf("done!\n");

	exit(EXIT_SUCCESS);
}
