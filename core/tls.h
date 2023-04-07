/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_TLS_H
#define LIBPATCH_CORE_TLS_H

#include "libpatch/patch.h"

#include "mem/alloc.h"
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

struct ret_handler_stack {
	size_t cnt;
	size_t len;
	struct ret_handler_info *infos;
};

struct coroutine {
	struct cds_list_head     node;
	struct ret_handler_stack ret_stack;
};

struct tls_infos {
	struct post_handler_info  post_info;
	struct ret_handler_stack  current_ret_stack;
	struct ret_handler_stack *pcurrent;
	struct ret_handler_stack  default_ret_stack;
	struct cds_list_head      coroutines;
	struct cds_list_head      node;
};

extern patch_err init_tls(void);
extern void fini_tls(void);
extern struct tls_infos *get_tls_infos(void);

static inline struct ret_handler_info *make_ret_infos(size_t N)
{
	size_t size;

	size = N * sizeof(struct ret_handler_info);

	size += pow2_padding(size, cache_l1_size);

	return xmemalign(cache_l1_size, size);
}

static inline void push_onto_ret_stack(struct ret_handler_stack *stack,
				       const struct ret_handler_info *info)
{
	if (stack->cnt == stack->len) {

		struct ret_handler_info *new_infos, *old_infos;

		stack->len *= 2;

		new_infos = make_ret_infos(stack->len);
		old_infos = stack->infos;

		memcpy(new_infos, old_infos,
		       stack->cnt * sizeof(struct ret_handler_info));

		stack->infos= new_infos;

		/* Coupled with thread fence in core/tls.c  */
		__atomic_thread_fence(__ATOMIC_RELEASE);

		xfree(old_infos);
	}

	stack->infos[stack->cnt++] = *info;
}

static inline struct ret_handler_info *pop_from_ret_stack(struct ret_handler_stack *stack)
{
	if (unlikely(0 == stack->cnt))  {
		panic("Trying to pop empty stack");
	}

	return &stack->infos[--stack->cnt];
}

#endif
