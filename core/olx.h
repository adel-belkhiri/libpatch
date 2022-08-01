/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_OLX_H
#define LIBPATCH_CORE_OLX_H

#include "libpatch/patch.h"

struct ret_handler_info {
	uptr         original_pc;
	void        *user_data;
	patch_probe  ret_probe;
};

struct olx_tls_buffers {
	void *write_buf;
	void *execute_buf;
	struct ret_handler_info *ret_stack;
	void *user_tls;
};

extern patch_err init_olx(void);
extern void fini_olx(void);
extern struct olx_tls_buffers *get_tls_olx(void);

#endif
