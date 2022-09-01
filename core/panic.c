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

__noreturn __attribute__((__format__(printf, 4, 5)))
void patch_panic(const char *file, int linum, const char *func_name, const char *fmt, ...)
{
	va_list ap;
	char buf[4096];
	char thread_name[64];
	void *bt[16];
	usize size;
	char bar[] = "================================================================================\n";

	if (panic_hook) {
		panic_hook(file, linum, func_name);
	}

	va_start(ap, fmt);

	pthread_getname_np(pthread_self(),
			   thread_name, array_size(thread_name));

	vsnprintf(buf, sizeof(buf), fmt, ap);

	va_end(ap);

	fprintf(stderr,
		"Thread [%d] `%s` panicked at [%s:%d] in %s(): %s\n",
		gettid(), thread_name, file, linum, func_name, buf);

	fprintf(stderr, "Backtrace:\n%s", bar);
	size = backtrace(bt, array_size(bt));
	backtrace_symbols_fd(bt, size, STDERR_FILENO);
	fputs(bar, stderr);

	fflush(NULL);

	/* Do not run atexit */
	_Exit(EXIT_FAILURE);
}

