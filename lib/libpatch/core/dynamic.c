/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <pthread.h>

#include <libpatch/patch.h>

#include "arch/dynamic.h"
#include "core/api.h"
#include "core/const.h"
#include "core/dynamic.h"
#include "core/tls.h"
#include "core/trampoline.h"
#include "utils/buf.h"
#include "utils/list.h"

static inline void push_ret_info(struct tls_infos *infos,
				 uptr *sp, void *user_data,
				 void (*ret_probe)(struct patch_exec_context *, u8))
{
	struct ret_handler_info ret_info;

	ret_info.original_pc = *sp;
	ret_info.user_data   = user_data;
	ret_info.ret_probe   = ret_probe;
	ret_info.pc_origin   = sp;

	push_onto_ret_stack(&infos->current_ret_stack, &ret_info);

	*sp = cast(uptr, &ret_post_handler);
}

static inline struct ret_handler_info *pop_ret_info(struct tls_infos *infos)
{
	return pop_from_ret_stack(&infos->current_ret_stack);
}

uptr ret_handler_generic(struct patch_exec_context *ctx,
			 struct probe_descriptor *pd)
{
	uptr ret;
	struct tls_infos *tls;

	tls = get_tls_infos();

	/* Coming from a return. */
	if (!pd) {
		const struct ret_handler_info *info = pop_ret_info(tls);

		ret = info->original_pc;

		ctx->program_counter = ret;
		ctx->user_data       = info->user_data;

		info->ret_probe(ctx, 1);

		goto out;
	}

	push_ret_info(tls,
		      cast(uptr*, ctx->stack_pointer + pd->ret_offset),
		      pd->user_data,
		      pd->procedure);

	ctx->program_counter  = pd->real_pc;
	ctx->user_data        = pd->user_data;
	ret                   = pd->olx_addr;

	pd->procedure(ctx, 0);
out:
	return ret;
}

static void restore_frame(const struct ret_handler_info *info)
{
	*(info->pc_origin) = info->original_pc;
}

__public
patch_status patch_stack_index(patch_stack_t stack_handle, size_t *index)
{
	API_ENTRY(api_ret);

	struct tls_infos *infos = get_tls_infos();

	if (PATCH_SYSTEM_STACK == stack_handle) {
		if (infos->pcurrent == &infos->default_ret_stack) {
			*index = infos->current_ret_stack.cnt;
		} else {
			*index = infos->default_ret_stack.cnt;
		}
	} else {
		struct stack *stack = cast(struct stack *, stack_handle);
		if (infos->pcurrent == &stack->ret_stack) {
			*index = infos->current_ret_stack.cnt;
		} else {
			*index = stack->ret_stack.cnt;
		}
	}

	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}

__public
patch_status patch_unwind(size_t index)
{
	API_ENTRY(api_ret);
	struct tls_infos *infos = get_tls_infos();
	size_t current_cnt      = infos->current_ret_stack.cnt;

	if (index < current_cnt) {

		infos->current_ret_stack.cnt = index;

		for (size_t k=index; k<current_cnt; ++k) {
			restore_frame(&infos->current_ret_stack.infos[k]);
		}

		api_ret = PATCH_OK;
	} else if (index == current_cnt) {
		/* NOP */
		api_ret = PATCH_OK;
	} else {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "index out of bound",
				     "#:index %zu #:max-index %zu",
				     index, current_cnt);
	}

	API_EXIT(api_ret);
}

static struct stack *make_stack(struct cds_list_head *head)
{
	struct stack *stack;

	stack = xmalloc(sizeof(struct stack));

	stack->ret_stack.cnt   = 0;
	stack->ret_stack.len   = 16;
	stack->ret_stack.infos = make_ret_infos(stack->ret_stack.len);

	CDS_INIT_LIST_HEAD(&stack->node);

	cds_list_add(&stack->node, head);

	return stack;
}

static void drop_stack(struct stack *stack)
{
	cds_list_del(&stack->node);

	xfree(stack->ret_stack.infos);

	xfree(stack);
}

__public
patch_status patch_this_task(patch_task_t *task)
{
	API_ENTRY(api_ret);

	*task   = cast(patch_task_t, get_tls_infos());
	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}

__public
patch_status patch_make_stack(patch_stack_t *handle)
{
	API_ENTRY(api_ret);

	struct tls_infos *infos = get_tls_infos();

	pthread_mutex_lock(&infos->stacks_mutex);
	*handle = cast(patch_stack_t, make_stack(&infos->stacks));
	pthread_mutex_unlock(&infos->stacks_mutex);

	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}

static bool check_stack_ref(struct stack *stack, struct tls_infos *infos)
{
	bool ret;

	pthread_mutex_lock(&infos->stacks_mutex);
	{
		struct stack *stack_it;

		cds_list_for_each_entry(stack_it, &infos->stacks, node) {
			if (stack_it == stack) {
				ret = true;
				goto valid_ref;
			}
		}

		ret = false;
	}
valid_ref:
	pthread_mutex_unlock(&infos->stacks_mutex);

	return ret;
}

__public
patch_status patch_drop_stack(patch_stack_t stack_handle)
{
	API_ENTRY(api_ret);

	struct stack *stack;
	struct tls_infos *infos;

	infos = get_tls_infos();
	stack = cast(struct stack *, stack_handle);

	if (!check_stack_ref(stack, infos)) {
		api_ret = push_error(PATCH_ERR_BAD_REF,
				     "stack is not in source task",
				     "#:stack %" PRIu64 " #:source %p",
				     stack_handle,
				     infos);
		goto out;
	}

	/*
 	 * We are dropping the current stack and a quick switch to the system
 	 * stack is made.
	 */
	if (&stack->ret_stack == infos->pcurrent) {
		/* Paired with atomic_load in migrate_stack. */
		__atomic_store_n(&infos->pcurrent,
				 &infos->default_ret_stack,
				 __ATOMIC_SEQ_CST);
		infos->current_ret_stack = *infos->pcurrent;
	}

	pthread_mutex_lock(&infos->stacks_mutex);
	drop_stack(stack);
	pthread_mutex_unlock(&infos->stacks_mutex);

	api_ret = PATCH_OK;
out:
	API_EXIT(api_ret);
}

__public
patch_status patch_switch_stack(patch_stack_t stack_handle)
{
	API_ENTRY(api_ret);

	struct tls_infos *infos;
	struct stack *stack;
	struct ret_handler_stack *new;

	infos = get_tls_infos();
	stack = cast(struct stack *, stack_handle);

	if (PATCH_SYSTEM_STACK == stack_handle) {
		new = &infos->default_ret_stack;
		goto skip_check;
	}

	if (!check_stack_ref(stack, infos)) {
		api_ret = push_error(PATCH_ERR_BAD_REF,
				     "stack is not in source task",
				     "#:stack %" PRIu64 " #:source %p",
				     stack_handle,
				     infos);
		goto out;
	}

	new = &stack->ret_stack;

skip_check:
	if (new != infos->pcurrent) {
		*infos->pcurrent         = infos->current_ret_stack;
		infos->current_ret_stack = *new;

		/* Paired with atomic_load in migrate_stack. */
		__atomic_store_n(&infos->pcurrent, new,
				 __ATOMIC_SEQ_CST);
	}

	api_ret = PATCH_OK;
out:
	API_EXIT(api_ret);
}

__public
patch_status patch_migrate_stack(patch_stack_t stack_handle,
				 patch_task_t dst_handle)
{
	API_ENTRY(api_ret);

	struct tls_infos *src, *dst;
	struct stack *stack;

	src   = get_tls_infos();
	dst   = cast(struct tls_infos *, dst_handle);
	stack = cast(struct stack *, stack_handle);

	/* Check if stack is valid. */
	if (!check_stack_ref(stack, src)) {
		api_ret = push_error(PATCH_ERR_BAD_REF,
				     "stack is not in source task",
				     "#:stack %" PRIu64 " #:source %p",
				     stack_handle,
				     src);
		goto out;
	}

	/* Paired with atomic_store in drop_stack and switch_stack. */
	if (__atomic_load_n(&src->pcurrent, __ATOMIC_SEQ_CST) ==
	    &stack->ret_stack) {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "trying to migrate the current stack",
				     NULL);
		goto out;
	} else if ((&stack->ret_stack == &src->default_ret_stack) ||
		   (PATCH_SYSTEM_STACK == stack_handle)) {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "trying to migrate the system stack",
				     NULL);
		goto out;
	}

	/* Remove the stack from our stacks list. */
	pthread_mutex_lock(&src->stacks_mutex);
	cds_list_del_init(&stack->node);
	pthread_mutex_unlock(&src->stacks_mutex);

	/* Do the migration. */
	if (!migrate_stack(stack, dst)) {
		api_ret = push_error(PATCH_ERR_BAD_REF,
				     "destination task is not valid",
				     "#:destination %p",
				     dst);
	} else {
		api_ret = PATCH_OK;
	}

out:
	API_EXIT(api_ret);
}

__public
patch_status patch_current_stack(patch_stack_t *pstack_handle)
{
	API_ENTRY(api_ret);

	struct tls_infos *infos;

	infos = get_tls_infos();

	if (infos->pcurrent == &infos->default_ret_stack) {
		*pstack_handle = PATCH_SYSTEM_STACK;
	} else {
		*pstack_handle = cast(patch_stack_t,
				      container_of(infos->pcurrent,
						   struct stack,
						   ret_stack));
	}

	api_ret = PATCH_OK;

	API_EXIT(api_ret);
}
