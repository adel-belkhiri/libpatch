/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2025 Olivier Dion <odion@efficios.com>
 */

#define _GNU_SOURCE

#include <assert.h>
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

#include <dlfcn.h>

#include <gum/gum.h>

#include "benchmark/io.h"

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

static GumInterceptor *interceptor;
static GumInvocationListener *listener;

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

static void do_patching(size_t from, size_t to)
{
	gum_interceptor_begin_transaction(interceptor);

	for (size_t i = from; i < to; ++i) {
		char fn[80];
		void *addr;

		snprintf(fn, sizeof(fn), "dummy_%zu", i);

		addr = dlsym(RTLD_DEFAULT, fn);

		assert(addr);

		GumAttachReturn ret;
		ret = gum_interceptor_attach(interceptor, addr, listener,
					     NULL, GUM_ATTACH_FLAGS_NONE);
		assert(ret == GUM_ATTACH_OK);
	}

	gum_interceptor_end_transaction(interceptor);
}

#define MAX_DUMMY 32768

int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;
	size_t i;
	size_t min, max;
	char buf;

	if (argc < 3) {
		die("Usage: memory-usage MIN MAX\n");
	}

	min = (size_t)atoll(argv[1]);
	max = (size_t)atoll(argv[2]);

	assert(max <= MAX_DUMMY);

	gum_init_embedded();

	interceptor = gum_interceptor_obtain();
	listener = gum_make_call_listener(on_enter, on_leave, NULL, NULL);

	safe_read(STDIN_FILENO, &buf, sizeof(buf));
	safe_write(STDOUT_FILENO, &buf, sizeof(buf));

	i = min;
	while (i < max) {
		safe_read(STDIN_FILENO, &buf, sizeof(buf));
		do_patching(i, 2 * i);
		safe_write(STDOUT_FILENO, &buf, sizeof(buf));
		i *= 2;
	}

	safe_read(STDIN_FILENO, &buf, sizeof(buf));
	safe_write(STDOUT_FILENO, &buf, sizeof(buf));

	g_object_unref(listener);
	g_object_unref(interceptor);
	gum_deinit_embedded();

	return EXIT_SUCCESS;
}
