/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_WXE_H
#define LIBPATCH_CORE_WXE_H

#include "libpatch/patch.h"

struct wxe_addr {
	void *wr;
	void *ex;
};

extern patch_err init_wxe(bool enable);
extern void fini_wxe(void);

extern bool wxe_fill_writable(struct wxe_addr *addr);
extern bool wxe_fill_executable(struct wxe_addr *addr);

#endif
