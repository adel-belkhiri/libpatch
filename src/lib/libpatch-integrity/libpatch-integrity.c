/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include <assert.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

#include <dlfcn.h>

#include <pthread.h>

#include <libpatch/patch.h>
#include <libpatch/tools.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		fflush(stderr);				\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (PATCH_OK != status) {		\
			die("%s:%d " #FN "(): %d",	\
			    __FILE__, __LINE__,		\
			    status);			\
		}					\
	})

static bool go = false;

static void *toggle_patches(void *nil)
{
	(void) nil;

	while (!__atomic_load_n(&go, __ATOMIC_ACQUIRE))
		;
	do {
		(void) patch_enable_all();
		(void) patch_commit();
		(void) patch_disable_all();
		(void) patch_commit();
	} while (__atomic_load_n(&go, __ATOMIC_ACQUIRE));

	return NULL;
}

cattr_public
int sigaction(int signum,
	      const struct sigaction *restrict act,
	      struct sigaction *restrict oldact)
{
	static int (*real_next)(int, const struct sigaction *restrict, struct sigaction *restrict);
	int (*next)(int, const struct sigaction *restrict, struct sigaction *restrict);

	next = __atomic_load_n(&real_next, __ATOMIC_RELAXED);

	if (unlikely(NULL == next)) {
		int (*null)(int, const struct sigaction *restrict, struct sigaction *restrict) = NULL;
		next = dlsym(RTLD_NEXT, "sigaction");
		if (!next) {
			panic("could not dlsym(sigaction)");
		}
		__atomic_compare_exchange_n(&real_next, &null, next, 0,
					    __ATOMIC_RELAXED, __ATOMIC_RELAXED);
	}

	switch (signum) {
	case SIGILL:		/* fall through */
	case SIGTRAP:
		if (act) {
			if (act->sa_sigaction != libpatch_on_trap) {
				return next(signum, NULL, oldact);
			}
			return next(signum, act, oldact);
		}
		/* fall through */
	default:
		return next(signum, act, oldact);
	}
}

cattr_public
sighandler_t signal(int signum, sighandler_t handler)
{
	static sighandler_t (*real_next)(int, sighandler_t);
	sighandler_t (*next)(int, sighandler_t);

	next = __atomic_load_n(&real_next, __ATOMIC_RELAXED);

	if (unlikely(NULL == next)) {
		sighandler_t (*null)(int, sighandler_t) = NULL;
		next = dlsym(RTLD_NEXT, "signal");
		if (!next) {
			panic("could not dlsym(signal)");
		}
		__atomic_compare_exchange_n(&real_next, &null, next, 0,
					    __ATOMIC_RELAXED, __ATOMIC_RELAXED);
	}

	switch (signum) {
	case SIGILL:		/* fall through */
	case SIGTRAP:
		return SIG_DFL;
		/* fall through */
	default:
		return next(signum, handler);
	}
}

cattr_public
int pthread_sigmask(int how, const sigset_t *set, sigset_t *oldset)
{
	static int (*real_next)(int, const sigset_t *, sigset_t *) = NULL;
	int (*next)(int, const sigset_t *, sigset_t *);

	next = __atomic_load_n(&real_next, __ATOMIC_RELAXED);

	if (unlikely(NULL == next)) {
		int (*null)(int, const sigset_t *, sigset_t *) = NULL;
		next = dlsym(RTLD_NEXT, "pthread_sigmask");
		if (!next) {
			die("could not dlsym(pthread_sigmask)");
		}
		__atomic_compare_exchange_n(&real_next, &null, next, 0,
					    __ATOMIC_RELAXED, __ATOMIC_RELAXED);
	}

	if ((SIG_BLOCK != how) &&
	    (SIG_SETMASK != how) &&
	    !set) {
		goto out;
	}

	sigdelset(cast(sigset_t *, set), SIGTRAP);
	sigdelset(cast(sigset_t *, set), SIGILL);

out:
	return next(how, set, oldset);
}

cattr_public
int sigprocmask(int how, const sigset_t *set, sigset_t *old)
{
	return pthread_sigmask(how, set, old);
}

static enum patch_exec_model_type get_integrity_exec_model_type(void)
{
	const char *type = getenv("LIBPATCH_INTEGRITY_EXEC_MODEL_TYPE");

	if (!type) {
		return PATCH_EXEC_MODEL_PROBE;
	}

	if (streq(type, "probe")) {
		return PATCH_EXEC_MODEL_PROBE;
	}

	if (streq(type, "around")) {
		return PATCH_EXEC_MODEL_PROBE_AROUND;
	}

	if (streq(type, "return")) {
		return PATCH_EXEC_MODEL_PROBE_RETURN;
	}

	fprintf(stderr, "Unknown exec model type `%s'\n", type);
	exit(EXIT_FAILURE);
}

cattr_ctor
static void init(void)
{
	struct patch_option options[] = {
		{
			.type       = PATCH_OPT_DEBUG_PATH,
			.debug_path = getenv("LIBPATCH_INTEGRITY_DEBUG_PATH"),
		},
	};

	static pthread_t spammer_thread;
	bool no_toggle = getenv("LIBPATCH_INTEGRITY_NO_TOGGLE");

	if (!no_toggle) {
		pthread_create(&spammer_thread, NULL, toggle_patches, NULL);
	}

	ensure_patch(patch_init, options, array_size(options));
	ensure_patch(patch_integrity,
		     getenv("LIBPATCH_INTEGRITY_MODULE"),
		     get_integrity_exec_model_type());
	ensure_patch(patch_enable_all);
	ensure_patch(patch_commit);

	if (!no_toggle) {
		pthread_detach(spammer_thread);
	}
	__atomic_store_n(&go, true, __ATOMIC_RELEASE);
}

cattr_dtor
static void fini(void)
{
#if 0
	/*
	 * Might fail if the call chain touches a patch node.  For example,
	 * _dl_fini could have been called from an OLX buffe.
	 *
	 * FIXME: Add a deadlock analysis phase in the GC.
	 *
	 * We also can not synchronize with the spammer thread because we would
	 * deadlock!
	 */
	(void) patch_fini();
#endif
	__atomic_store_n(&go, false, __ATOMIC_RELEASE);

}
