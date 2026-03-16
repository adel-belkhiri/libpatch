/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2025 Olivier Dion <odion@efficios.com>
 */

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <dlfcn.h>

#include <gum/gum.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define NSEC_PER_SEC  1000000000UL

static uint64_t gettime(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);

	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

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

int main(int argc, char *argv[])
{
	uint64_t then, now;
	long long count;
	size_t patch_count;
	void **dummies;
	GumInterceptor *interceptor;
	GumInvocationListener *listener;

	if (argc < 2) {
		fprintf(stderr, "Usage: %s COUNT\n", argv[0]);
		exit(EXIT_FAILURE);
	}

	count = atoll(argv[1]);
	patch_count = (size_t)count;

	dummies = calloc(patch_count, sizeof(void *));
	assert(dummies);

	for (size_t k = 0; k < patch_count; ++k) {
		char sym[80];
		snprintf(sym, sizeof(sym), "dummy_%zu", k);
		dummies[k] = dlsym(RTLD_DEFAULT, sym);
		assert(dummies[k]);
	}

	then = gettime();

	gum_init_embedded();

	interceptor = gum_interceptor_obtain();
	listener = gum_make_call_listener(on_enter, on_leave, NULL, NULL);

	gum_interceptor_begin_transaction(interceptor);

	for (size_t k = 0; k < patch_count; ++k) {
		GumAttachReturn ret;
		ret = gum_interceptor_attach(interceptor, dummies[k], listener,
					     NULL, GUM_ATTACH_FLAGS_NONE);
		assert(ret == GUM_ATTACH_OK);
	}

	gum_interceptor_end_transaction(interceptor);

	now = gettime();

	g_object_unref(listener);
	g_object_unref(interceptor);
	gum_deinit_embedded();

	free(dummies);

	printf("%" PRIu64 "\n", now - then);

	return EXIT_SUCCESS;
}
