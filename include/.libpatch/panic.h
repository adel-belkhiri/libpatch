/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

extern void patch_panic(const char *file, int linum, const char *func_name, const char *fmt, ...) __noreturn;
extern void (*panic_hook)(const char *, int, const char *);

#define panic(ARGS...) patch_panic(__FILE__, __LINE__, __PRETTY_FUNCTION__, ##ARGS)
