/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2021 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * core/panic.c - Panic routine to end program abruptly.
 */

#include <execinfo.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <pthread.h>

void (*panic_hook)(const char *, int, const char *) = NULL;

#  define print_backtrace()						\
	do {								\
		void *bt[16];						\
		usize size;						\
		fflush(stdout);						\
		fprintf(stderr, "Backtrace:\n%s", "================================================================================\n"); \
		fflush(stderr);						\
		size = backtrace(bt, array_size(bt));			\
		backtrace_symbols_fd(bt, size, STDERR_FILENO);		\
		fprintf(stderr, "================================================================================\n"); \
		fflush(stderr);						\
	} while(0)

__weak __noreturn __attribute__((__format__(printf, 4, 5)))
void patch_panic(const char *file, int linum, const char *func_name, const char *fmt, ...)
{
	va_list ap;
	char buf[4096];
	char thread_name[64];

	if (panic_hook) {
		panic_hook(file, linum, func_name);
	}

	va_start(ap, fmt);

	pthread_getname_np(pthread_self(),
			   thread_name, array_size(thread_name));

	vsnprintf(buf, sizeof(buf), fmt, ap);

	va_end(ap);

	fprintf(stderr,
		"Thread `%s` panicked at [%s:%d] in %s(): %s\n",
		thread_name, file, linum, func_name, buf);

	print_backtrace();

	fflush(stderr);

	/* Do not run atexit */
	_Exit(EXIT_FAILURE);
}

