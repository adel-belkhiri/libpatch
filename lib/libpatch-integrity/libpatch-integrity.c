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

static void dummy_probe(struct patch_exec_context *ctx, u8 post_or_ret)
{
	(void) ctx;
	(void) post_or_ret;
}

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

__public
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

__public
int sigprocmask(int how, const sigset_t *set, sigset_t *old)
{
	return pthread_sigmask(how, set, old);
}

__attribute__((constructor))
static void init(void)
{
	struct patch_option options[] = {
		{
			.type       = PATCH_OPT_DEBUG_PATH,
			.debug_path = getenv("LIBPATCH_INTEGRITY_DEBUG_PATH"),
		},
	};

	static pthread_t spammer_thread;

	unsetenv("LD_PRELOAD");

	pthread_create(&spammer_thread, NULL, toggle_patches, NULL);

	ensure_patch(patch_init, options, array_size(options));
	ensure_patch(patch_integrity, getenv("LIBPATCH_INTEGRITY_MODULE"));
	ensure_patch(patch_enable_all);
	ensure_patch(patch_commit);

	pthread_detach(spammer_thread);
	__atomic_store_n(&go, true, __ATOMIC_RELEASE);
}

__attribute__((destructor))
static void fini(void)
{
	/*
	 * Might fail if the call chain touches a patch node.  For example,
	 * _dl_fini could have been called from an OLX buffe.
	 *
	 * FIXME: Add a deadlock analysis phase in the GC.
	 *
	 * We also can not synchronize with the spammer thread because we would
	 * deadlock!
	 */
#if 0
	(void) patch_fini();
#endif
	__atomic_store_n(&go, false, __ATOMIC_RELEASE);

}
