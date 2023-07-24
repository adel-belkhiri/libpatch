/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_TLS_H
#define LIBPATCH_CORE_TLS_H

#include <sys/mman.h>

#include <libpatch/patch.h>

#include "core/const.h"
#include "mem/alloc.h"
#include "utils/list.h"

struct post_handler_info {
	void             (*probe)(struct patch_exec_context *, u8);
	uptr               k;
	uptr               real_pc;
	void              *user_data;
	bool               restore_extended_states;
};

struct ret_handler_info {
	void             (*ret_probe)(struct patch_exec_context *, u8);
	uptr               original_pc;
	uptr              *pc_origin;
	void              *user_data;
};

struct ret_handler_stack {
	size_t cnt;
	size_t len;
	struct ret_handler_info *infos;
};

struct stack {
	struct cds_list_head     node;
	struct ret_handler_stack ret_stack;
};

struct tls_infos {
	struct post_handler_info  post_info;
	struct ret_handler_stack  current_ret_stack;
	struct ret_handler_stack *pcurrent;
	struct ret_handler_stack  default_ret_stack;
	pthread_mutex_t           stacks_mutex;
	struct cds_list_head      stacks;
	struct cds_list_head      node;
};

extern patch_status init_tls(void);
extern void fini_tls(void);
extern struct tls_infos *make_tls_infos(void);
extern bool migrate_stack(struct stack *stack, struct tls_infos *infos);

extern __thread struct tls_infos *tls_infos;

static inline struct tls_infos *get_tls_infos(void)
{
	struct tls_infos *infos = tls_infos;

	if (likely(infos)) {
		return infos;
	}

	return tls_infos = make_tls_infos();
}

static inline struct ret_handler_info *make_ret_infos(size_t N)
{
	size_t size;

	size = N * sizeof(struct ret_handler_info);

	size += pow2_padding(size, system_page_size);

	return mmap(NULL, size,
		    PROT_READ | PROT_WRITE,
		    MAP_ANONYMOUS | MAP_PRIVATE,
		    -1, 0);
}

static inline void drop_ret_infos(struct ret_handler_info *infos,
				  size_t N)
{
	munmap(infos,
	       pow2_padding(N * sizeof(struct ret_handler_info),
			    system_page_size));
}

static inline void push_onto_ret_stack(struct ret_handler_stack *stack,
				       const struct ret_handler_info *info)
{
	if (stack->cnt == stack->len) {

		struct ret_handler_info *new_infos, *old_infos;
		size_t old_len;

		old_len    = stack->len;
		stack->len = 2 * old_len;

		new_infos = make_ret_infos(stack->len);
		old_infos = stack->infos;

		memcpy(new_infos, old_infos,
		       stack->cnt * sizeof(struct ret_handler_info));

		stack->infos = new_infos;

		/* Coupled with thread fence in core/tls.c  */
		__atomic_thread_fence(__ATOMIC_SEQ_CST);

		drop_ret_infos(old_infos, old_len);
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
