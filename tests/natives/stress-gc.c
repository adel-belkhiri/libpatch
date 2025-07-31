/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE
#endif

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
static void identity2(int *x);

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

static void stress_gc(enum patch_exec_model_type exec_model_type)
{
	struct patch_location location = {
		.type        = PATCH_LOCATION_RANGE,
		.direction   = PATCH_LOCATION_FORWARD,
		.algorithm   = PATCH_LOCATION_FIRST,
		.range.lower = cast(uptr, &identity),
		.range.upper = 0,
	};

	struct patch_exec_model exec_model = {
		.type                    = exec_model_type,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.procedure         = &probe,
		.probe.user_data         = NULL,
	};

	patch_t patch;

	patch_attr attr;

	ensure_patch(patch_init, NULL, 0);
	ensure_patch(patch_attr_init, &attr, sizeof(attr));
	ensure_patch(patch_attr_set_initial_state, &attr, PATCH_ENABLED);

	ensure_patch(patch_make,
		     &location,
		     &exec_model,
		     &attr,
		     &patch,
		     NULL);

	location.range.lower = cast(uptr, &identity2);
	exec_model.probe.user_data = cast(void *, 1);

	ensure_patch(patch_make,
		     &location,
		     &exec_model,
		     &attr,
		     &patch,
		     NULL);

	ensure_patch(patch_commit);
	ensure_patch(patch_attr_fini, &attr);

	while (1) {
		patch_status status = patch_fini();
		switch (status) {
		case PATCH_OK:
			return;
		case PATCH_ERR_GC:
			break;
		default:
			die("Fatal error in patch_fini(): %d",
			    status);
		}
	}
}

static void probe(struct patch_exec_context *ctx, u8 ret)
{
	(void) ctx;
	(void) ret;

	if (ctx->user_data) {
		(void) pthread_kill(pthread_self(), SIGUSR1);
	}
}

cattr_noinline
static void identity2(int *x)
{
	ENSURE_PATCHABLE;
	__atomic_store_n(x, *x, __ATOMIC_SEQ_CST);
}

cattr_noinline
static int identity(int x)
{
	ENSURE_PATCHABLE;
	identity2(&x);
	return x;
}

static bool run = true;

static void *worker(void *nil)
{
	(void) nil;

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
	(void) sig;
	(void) info;
	(void) ucontext;

	usleep(1000);
}

static void on_segv(int sig, siginfo_t *info, void *ucontext)
{
	(void) sig;
	(void) info;
	(void) ucontext;

	printf("SEGV: %d %p\n", gettid(),
	       info->si_addr);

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

int main(void)
{
	long ncpu;
	long max_loop;
	const char *max_loop_env;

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

	enum patch_exec_model_type models[] = {
		PATCH_EXEC_MODEL_PROBE,
		PATCH_EXEC_MODEL_PROBE_AROUND,
		PATCH_EXEC_MODEL_PROBE_RETURN,
	};

	for (long i=0; i<max_loop; ++i) {
		stress_gc(models[i % array_size(models)]);
	}

	__atomic_store_n(&run, false, __ATOMIC_RELEASE);
	for (long i=0; i<ncpu-1; ++i) {
		pthread_join(threads[i], NULL);
	}

	printf("done!\n");

	exit(EXIT_SUCCESS);
}
