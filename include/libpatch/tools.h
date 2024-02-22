/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_TOOLS_H
#define LIBPATCH_TOOLS_H

enum patch_coverage_format {
	PATCH_COVERAGE_JSON,
	PATCH_COVERAGE_SEXP,
};

/* Utilities. */
extern patch_status patch_resolve(const char *module, const char *function,
				  uintptr_t *function_address,
				  size_t *function_size);

extern patch_status patch_coverage(const char *module, int out,
				   enum patch_coverage_format fmt);

extern patch_status patch_integrity(const char *module);

#include <signal.h>

extern void libpatch_on_trap(int sig, siginfo_t *info, void *ucontext);

#endif /* LIBPATCH_TOOLS_H */
