/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifdef LIBPATCH_CORE
extern void patch_panic(const char *file, int linum, const char *func_name, const char *fmt, ...) cattr_noreturn;
extern void (*panic_hook)(const char *, int, const char *);

#  define panic(ARGS...) patch_panic(__FILE__, __LINE__, __PRETTY_FUNCTION__, ##ARGS)

#else
# include <stdlib.h>
# include <stdio.h>

#  define panic(FMT, ARGS...)						\
	do {								\
		fprintf(stderr, FMT, ##ARGS);				\
		exit(EXIT_FAILURE);					\
	} while (0)
#endif
