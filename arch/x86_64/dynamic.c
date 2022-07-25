/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <urcu/urcu-bp.h>

#include "core/internal.h"

struct post_handler_info {
	patch_probe post_probe;
	uptr        k;
	uptr        caller;
	void       *user_data;
};

/*
 * Slow path.
 */
void on_trap(int sig, siginfo_t *info, void *ucontext)
{
	(void)sig;
	(void)info;

	struct patch_struct_ref *ref;
	struct olx_tls_buffers *local_olx;
	mcontext_t *mctx;
	uptr rip, next;

	mctx = &cast(ucontext_t*, ucontext)->uc_mcontext;

	rip  = cast(uptr, mctx->gregs[REG_RIP]);
	next = rip + CALL_INSN_SIZE;

	rcu_read_lock_bp();

	ref = find_patch(rip, NULL);

	/*
	 * If we don't find a patch, it means that by the time we've triggered
	 * the interrupt and we end up here, the tracepoint has been removed.
	 * The correct thing to do here is to simply return.
	 */
	if (ref) {

		struct patch_struct *patch = ref->patch;

		if (patch_origin(patch) == rip) {
			mctx->gregs[REG_RIP] = patch->trampoline;

			/* Simulate call for non leaf functions or fentry. */
			if (!is_patch_leaf(patch) || is_patch_fentry(patch)) {
				mctx->gregs[REG_RSP] -= 8;
				memcpy(cast(void*, mctx->gregs[REG_RSP]),
				       &next, sizeof(next));
			}
		} else {
			ssize_t olx_offset;

			olx_offset = -1;
			for (size_t i=1; i<patch->region_insns_cnt; ++i) {
				if (patch_insn(patch, i)->address == rip) {
					olx_offset = patch->olx_offsets[i];
					break;
				}
			}

			assert(olx_offset >= 0);

			local_olx = get_tls_olx();

			assert(patch->olx_entry.begin);
			assert(patch->olx_entry.qword_cnt);

			memcpy(local_olx->write_buf,
			       cast(void*, patch->olx_entry.begin),
			       8 * patch->olx_entry.qword_cnt);

			mctx->gregs[REG_RIP] = cast(uptr,
						    (local_olx->execute_buf +
						     olx_offset));
		}
	}

	rcu_read_unlock_bp();
}

/*
 * It's unclear why ASAN must be disabled here.  Tests are not passing
 * otherwise.
 */
__attribute__((no_sanitize_address))
__attribute__((target("general-regs-only")))
static uptr do_dynamic_tp_entry(struct trampoline_info *tinfo, struct patch_probe_context *ctx)
{
	uptr ret;
	patch_probe probe;
	struct olx_tls_buffers *local_olx;
	struct post_handler_info info;
	uptr expected_tag;
	s64 post_probe_pc_offset;
	void *write_buf;
	uptr olx_addr;
	u64 olx_size;
	u64 index;

	index    = 0;
	olx_addr = 0;
	olx_size = 0;

	/* How can we preserve these from abort? */
	expected_tag = ctx->pc;
	local_olx    = get_tls_olx();
	write_buf    = local_olx->write_buf + sizeof(info);
abort:
	rseq_after_asm_goto();
	asm volatile goto (
		RSEQ_ASM_DEFINE_TABLE(3, 1f, 2f, 4f)
		RSEQ_ASM_DEFINE_EXIT_POINT(1f, %l[bad_tag])
		RSEQ_ASM_STORE_RSEQ_CS(1, 3b, RSEQ_ASM_TP_SEGMENT:RSEQ_CS_OFFSET(%[rseq_offset]))

		/* Check tag of trampoline. */
		"cmp %[expected_tag], %[real_tag]\n\t"
		"jne %l[bad_tag]\n\t"

		/* Copy infos.*/
		"movq %[i_probe], %[o_probe]\n\t"
		"movq %[i_post_probe], %[o_post_probe]\n\t"
		"movq %[i_user_data], %[o_user_data]\n\t"
		"movq %[i_olx_addr], %[io_olx_addr]\n\t"
		"movswq %[i_pp_off], %[o_pp_off]\n\t"
		"movzw %[i_olx_size], %[io_olx_size]\n\t"

		/* Copy OLX. */
		"xor %[index], %[index]\n\t"
		"next_qword:\n\t"
		"movq (%[io_olx_addr], %[index], 8), %%rax\n\t"
		"movq %%rax, (%[write_buf], %[index], 8)\n\t"
		"add $1, %[index]\n\t"
		"cmp %[io_olx_size], %[index]\n\t"
		"jb next_qword\n\t"
		"2:\n\t"
		RSEQ_ASM_DEFINE_ABORT(4, "", abort)

		: [o_pp_off]     "=r" (post_probe_pc_offset),
		  [o_user_data]  "=r" (ctx->user_data),
		  [o_post_probe] "=r" (info.post_probe),
		  [o_probe]      "=r" (probe),
		  [io_olx_addr]  "+r" (olx_addr),
		  [io_olx_size]  "+r" (olx_size),
		  [index]        "+r" (index),
		  [write_buf]    "+r" (write_buf)

		: [rseq_offset]  "r" (rseq_offset),
		  [expected_tag] "r" (expected_tag),
		  [real_tag]     "m" (tinfo->tag),
		  [i_probe]      "m" (tinfo->probe),
		  [i_post_probe] "m" (tinfo->post_probe),
		  [i_user_data]  "m" (tinfo->user_data),
		  [i_pp_off]     "m" (tinfo->post_probe_pc_offset),
		  [i_olx_addr]   "m" (tinfo->olx_addr),
		  [i_olx_size]   "m" (tinfo->olx_size)

		  /*
		   * rax is already clobbered by store of cs_addr.  We take
		   * advantage of that by reeusing this register for the loop
		   * index.
		   */
		: "memory", "cc", "rax"

		: abort, bad_tag
		);

	rseq_after_asm_goto();

	/* SUCCESS */
	probe(ctx);

	ret = cast(uptr, local_olx->execute_buf + sizeof(info));

	if (info.post_probe) {
		info.caller    = ctx->pc;
		info.k         = ctx->pc + post_probe_pc_offset;
		info.user_data = ctx->user_data;
		memcpy(local_olx->write_buf, &info, sizeof(info));
	}

	goto out;

bad_tag:
	rseq_after_asm_goto();
	/* Restart current instruction. */
	ret = ctx->pc;
out:
	return ret;
}

static uptr do_dynamic_post_tp_entry(struct patch_probe_context *ctx)
{
	struct olx_tls_buffers *local_olx;
	struct post_handler_info *info;

	local_olx = get_tls_olx();

	info = local_olx->write_buf;

	ctx->pc        = info->caller;
	ctx->user_data = info->user_data;

	info->post_probe(ctx);

	return info->k;
}

uptr dynamic_tp_entry(struct trampoline_info *tinfo, struct patch_probe_context *ctx)
{
	if (tinfo) {
		return do_dynamic_tp_entry(tinfo, ctx);
	}
	return do_dynamic_post_tp_entry(ctx);
}

static uptr do_dynamic_tp_leaf_entry(struct trampoline_info *tinfo,
				     struct patch_probe_context *ctx)
{
	struct post_handler_info info;
	uptr ret;
	int saved_errno;
	patch_probe probe;
	struct olx_tls_buffers *local_olx;

	saved_errno = errno;

	ctx->pc        = tinfo->tag;
	ctx->user_data = tinfo->user_data;
	probe          = tinfo->probe;
	local_olx      = get_tls_olx();
	ret            = cast(uptr, local_olx->execute_buf + sizeof(info));

	/*
	 * To avoid multiple thread local storages, we use a little bit
	 * of the first space in the OLX buffer TLS for storing our
	 * post probe, its continuation and the user data.
	 */
	if (tinfo->post_probe) {

		info.post_probe = tinfo->post_probe;
		info.k          = ctx->pc + tinfo->post_probe_pc_offset;
		info.caller     = ctx->pc;
		info.user_data  = ctx->user_data;

		memcpy(local_olx->write_buf, &info, sizeof(info));
	}

	memcpy(local_olx->write_buf + sizeof(info),
	       cast(void*, tinfo->olx_addr),
	       8 * tinfo->olx_size);

	probe(ctx);

	errno = saved_errno;

	return ret;
}

static uptr do_dynamic_post_tp_leaf_entry(struct patch_probe_context *ctx)
{
	struct olx_tls_buffers *local_olx;
	struct post_handler_info *info;
	u8 abs_jmp[] = {
		/* lea 128(%rsp), %rsp */
		0x48, 0x8d, 0xa4, 0x24, 0x80, 0x00, 0x00, 0x00,
		/* jmp *0x0(%rip) */
		0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	};

	local_olx = get_tls_olx();

	info = local_olx->write_buf;

	ctx->pc        = info->caller;
	ctx->user_data = info->user_data;

	/* Restore red zone + absolute jump. */
	memcpy(local_olx->write_buf + sizeof(*info),
	       &abs_jmp, sizeof(abs_jmp));

	/* Target of absolute jump is continuation of computation. */
	memcpy(local_olx->write_buf + sizeof(*info) + sizeof(abs_jmp),
	       &info->k, sizeof(uptr));

	info->post_probe(ctx);

	return cast(uptr, local_olx->execute_buf + sizeof(*info));
}

uptr dynamic_tp_leaf_entry(struct trampoline_info *tinfo,
			  struct patch_probe_context *ctx)
{
	if (tinfo) {
		return do_dynamic_tp_leaf_entry(tinfo, ctx);
	}
	return do_dynamic_post_tp_leaf_entry(ctx);
}
