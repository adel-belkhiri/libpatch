/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_TLS_H
#define LIBPATCH_CORE_TLS_H

#include "libpatch/patch.h"

#include "utils/list.h"

struct post_handler_info {
	patch_probe probe;
	uptr        k;
	uptr        real_pc;
	void       *user_data;
};

struct ret_handler_info {
	patch_probe  ret_probe;
	uptr         original_pc;
	uptr        *pc_origin;
	void        *user_data;
};

struct coroutine {
	struct cds_list_head     node;
	struct ret_handler_info *ret_stack;
};


struct tls_infos {
	struct post_handler_info  post_info;
	struct ret_handler_info  *current_ret_stack;
	struct ret_handler_info  *default_ret_stack;
	struct cds_list_head      coroutines;
	void                     *dyn_execute;
	void                     *dyn_write;
};

extern patch_err init_tls(void);
extern void fini_tls(void);
extern struct tls_infos *get_tls_infos(void);

#endif
