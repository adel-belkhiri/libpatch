/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <errno.h>

#include "core/internal.h"
#include "utils/buf.h"
#include "utils/list.h"

static uptr do_dynamic_post_tp_entry(struct patch_probe_context *ctx,
				     struct tls_infos* infos)
{
	struct post_handler_info *info;
	u8 dyn_olx[] = {
		/* pop %rdi */
		0x5f,
		/* jmp *0x0(%rip) */
		0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	};

	info = &infos->post_info;

	ctx->pc        = info->real_pc;
	ctx->user_data = info->user_data;

	info->probe(ctx, true);

	memcpy(infos->dyn_write, dyn_olx, sizeof(dyn_olx));
	memcpy(infos->dyn_write + sizeof(dyn_olx), &info->k, sizeof(info->k));

	return cast(uptr, infos->dyn_execute);
}

uptr dynamic_tp_entry(struct trampoline_info *tinfo,
		      struct patch_probe_context *ctx)
{
	struct tls_infos *infos;
	int saved_errno;
	uptr ret;

	saved_errno = errno;

	if (tinfo) {

		ctx->pc        = tinfo->real_pc;
		ctx->user_data = tinfo->user_data;

		tinfo->probe(ctx, false);

		if (tinfo->has_post_probe) {

			struct post_handler_info *post_info;

			infos = get_tls_infos();

			post_info = &infos->post_info;

			post_info->probe      = tinfo->probe;
			post_info->real_pc    = tinfo->real_pc;
			post_info->k          = tinfo->real_pc + tinfo->k;
			post_info->user_data  = ctx->user_data;
		}

		ret =  tinfo->olx_addr;

	} else {
		ret = do_dynamic_post_tp_entry(ctx, get_tls_infos());
	}

	errno = saved_errno;

	return ret;
}

static void push_ret_info(struct tls_infos *infos,
			  uptr *sp, void *user_data,
			  patch_probe ret_probe)
{
	struct ret_handler_info ret_info;

	ret_info.original_pc = *sp;
	ret_info.user_data   = user_data;
	ret_info.ret_probe   = ret_probe;
	ret_info.pc_origin   = sp;

	buf_push(infos->current_ret_stack, &ret_info);

	*sp = cast(uptr, &fentry_post_handler);
}

static struct ret_handler_info *pop_ret_info(struct tls_infos *buf)
{

	struct ret_handler_info *ret = buf_pop(buf->current_ret_stack);

	if (unlikely(!ret)) {
		panic("Incoherence with retprobe stack");
	}

	return ret;
}

uptr dynamic_tp_fentry(struct trampoline_info *tinfo,
		       struct patch_probe_context *ctx)
{
	struct tls_infos *infos;
	int saved_errno;
	uptr ret;

	saved_errno = errno;

	infos = get_tls_infos();

	push_ret_info(infos,
		      cast(uptr*, ctx->sp),
		      tinfo->user_data,
		      tinfo->probe);

	ctx->pc        = tinfo->real_pc;
	ctx->user_data = tinfo->user_data;

	tinfo->probe(ctx, false);

	ret = tinfo->olx_addr;

	errno = saved_errno;

	return ret;
}

uptr dynamic_tp_fentry_exit(struct patch_probe_context *ctx)
{
	const struct ret_handler_info *info;
	struct tls_infos *infos;
	uptr ret;

	infos = get_tls_infos();

	info = pop_ret_info(infos);

	ctx->pc        = ret = info->original_pc;
	ctx->user_data = info->user_data;

	info->ret_probe(ctx, true);

	return ret;
}

static void restore_frame(const struct ret_handler_info *info)
{
	*(info->pc_origin) = info->original_pc;
}

__public
patch_err patch_unwind(size_t at)
{
	patch_err err;
	struct tls_infos *infos;
	size_t current_cnt;

	err = PATCH_EFAIL;

	infos       = get_tls_infos();
	current_cnt = buf_cnt(infos->current_ret_stack);

	if (at < current_cnt) {

		for (size_t i=at; i<current_cnt; ++i) {
			restore_frame(&infos->current_ret_stack[i]);
		}

		buf_truncate(infos->current_ret_stack, at);
		err = PATCH_OK;
	}

	return err;
}

static struct coroutine *make_coroutine(struct cds_list_head *head)
{
	struct coroutine *co;

	co = xmalloc(sizeof(struct coroutine));

	buf_new(co->ret_stack);

	CDS_INIT_LIST_HEAD(&co->node);

	cds_list_add(&co->node, head);

	return co;
}

static void drop_coroutine(struct coroutine *co)
{
	cds_list_del(&co->node);

	buf_del(co->ret_stack);

	xfree(co);
}

__public
patch_err patch_make_coroutine(patch_coroutine_t *handle)
{
	struct tls_infos *infos;

	infos = get_tls_infos();

	*handle = make_coroutine(&infos->coroutines);

	return PATCH_OK;
}

__public
patch_err patch_switch_coroutine(patch_coroutine_t handle)
{
	struct tls_infos *infos;
	struct coroutine *co;

	infos = get_tls_infos();
	co    = handle;

	infos->current_ret_stack = co->ret_stack;

	return PATCH_OK;
}

__public
patch_err patch_drop_coroutine(patch_coroutine_t handle)
{
	struct coroutine *co;
	struct tls_infos *infos;

	infos = get_tls_infos();
	co    = handle;

	if (co->ret_stack == infos->current_ret_stack) {
		infos->current_ret_stack = infos->default_ret_stack;
	}

	drop_coroutine(co);

	return PATCH_OK;
}


#if __x86_64__
static uptr do_dynamic_post_tp_leaf_entry(struct patch_probe_context *ctx,
					  struct tls_infos* infos)
{
	struct post_handler_info *info;
	u8 dyn_olx[] = {
		/* pop %rdi */
		0x5f,
		/* lea 128(%rsp), %rsp */
		0x48, 0x8d, 0xa4, 0x24, 0x80, 0x00, 0x00, 0x00,
		/* jmp *0x0(%rip) */
		0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	};

	info = &infos->post_info;

	ctx->pc        = info->real_pc;
	ctx->user_data = info->user_data;

	info->probe(ctx, true);

	memcpy(infos->dyn_write, dyn_olx, sizeof(dyn_olx));
	memcpy(infos->dyn_write + sizeof(dyn_olx), &info->k, sizeof(info->k));

	return cast(uptr, infos->dyn_execute);
}

uptr dynamic_tp_leaf_entry(struct trampoline_info *tinfo,
			   struct patch_probe_context *ctx)
{
	struct tls_infos *infos;
	int saved_errno;
	uptr ret;

	saved_errno = errno;

	infos = get_tls_infos();

	if (tinfo) {

		ctx->pc        = tinfo->real_pc;
		ctx->user_data = tinfo->user_data;

		tinfo->probe(ctx, false);

		if (tinfo->has_post_probe) {

			struct post_handler_info *post_info;

			infos = get_tls_infos();

			post_info = &infos->post_info;

			post_info->probe      = tinfo->probe;
			post_info->real_pc    = tinfo->real_pc;
			post_info->k          = tinfo->real_pc + tinfo->k;
			post_info->user_data  = ctx->user_data;
		}

		ret =  tinfo->olx_addr;

	} else {
		ret = do_dynamic_post_tp_leaf_entry(ctx, infos);
	}

	errno = saved_errno;

	return ret;
}
#endif	/* __x86_64__ */
