/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dirent.h>
#include <errno.h>
#include <signal.h>

#include <sys/types.h>

#include "core/internal.h"
#include "mem/alloc.h"
#include "utils/buf.h"
#include "utils/page.h"

static u8 trampoline_text[] = {
	/* push %rdi */
	0x57,
	/* lea 0x0c(%rip), %rdi */
	0x48, 0x8d, 0x3d, 0x0c, 0x00, 0x00, 0x00,
	/* jmp *DISP(%rip) */
	0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	/* Alignment */
	0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc,
};

static u8 trampoline_leaf_text[] = {
	/* lea -128(%rsp), %rsp */
	0x48, 0x8d, 0x64, 0x24, 0x80,
	/* push %rdi */
	0x57,
	/* lea 0x7(%rip), %rdi */
	0x48, 0x8d, 0x3d, 0x07, 0x00, 0x00, 0x00,
	/* jmp *DISP(%rip) */
	0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	/* Alignment */
	0xcc,
};

static inline void store_byte(uptr at, u8 byte)
{
	memcpy(cast(void*, at), &byte, sizeof(u8));
}

static inline void store_patch_head(struct patch_struct *patch, u8 byte)
{
	store_byte(patch_head(patch), byte);
}

static inline void store_trap(struct patch_struct *patch)
{
	store_patch_head(patch, trap_byte);
}

static void store_jmp(struct patch_struct *patch)
{
	u8 opcode;

	if (patch->arch.flags & X86_64_LEAF_FUNC) {
		opcode = 0xe9;
	} else {
		opcode = 0xe8;
	}

	store_patch_head(patch, opcode);
}

static bool can_reach(struct patch_struct *patch, void *target)
{
	uptr origin = patch_origin(patch);
	void *next  = cast(void*, origin + CALL_INSN_SIZE);

	ptrdiff_t jmp_tgt = target - next;

	return !(jmp_tgt < -4294967296 || jmp_tgt > 4294967295);
}

static void replace_body(struct patch_struct *patch)
{
	uptr origin = patch_origin(patch);
	uptr head   = patch_head(patch);
	void *next  = cast(void*, origin + CALL_INSN_SIZE);
	void* tgt   = cast(void*, patch->trampoline);
	size_t size;

	s32 jmp_tgt = tgt - next;

	if (!can_reach(patch, tgt)) {
		panic("Can't reach patch trampoline");
	}

	/* Store offset. */
	memcpy(cast(void*, head) + 1, &jmp_tgt, sizeof(jmp_tgt));

	size = 0;
	for (size_t i=0; i<patch->orig_insns_count; ++i) {
		size += patch->orig_insns[i].size;
	}

	/* Fill the rest with int3 so we can correcty disassemble again. */
	memset(cast(void*, head + CALL_INSN_SIZE), 0xcc, size - CALL_INSN_SIZE);
}

static void restore_body(struct patch_struct *patch)
{
	uptr head   = patch_head(patch);
	uptr origin = patch_origin(patch);

	/* Restore original body. */
	for (size_t i=1; i<patch->orig_insns_count; ++i) {

		ptrdiff_t diff;

		diff = patch->orig_insns[i].address - origin;

		assert(diff > 0);

		memcpy(cast(void*, head + diff),
		       &patch->orig_insns[i].bytes,
		       patch->orig_insns[i].size);
	}

	/* Remove offset. */
	memcpy(cast(void*, head + 1),
	       &patch->orig_insns[0].bytes[1],
	       patch->orig_insns[0].size - 1);
}

static void restore_head(struct patch_struct *patch)
{
	memcpy(cast(void*, patch_head(patch)),
	       &patch->orig_insns[0].bytes[0], 1);
}


#define ensure_membarrier(CMD)				\
	if (unlikely(membarrier(CMD, 0, 0) < 0))	\
		panic("membarrier() - %m")

static void sync_cores(void)
{
	ensure_membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED_SYNC_CORE);
}

static void sync_rseq(void)
{
	ensure_membarrier(MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED_RSEQ);
}

#undef ensure_membarrier


static struct patch_struct **patches_list;

void patch_begin_arch(void)
{
	buf_new(patches_list);
}

void patch_arch(struct patch_struct *patch)
{
	switch (patch->arch.algo) {
	case ARCH_ALGO_FIT:
		store_trap(patch);
		break;
	}

	buf_push(patches_list, &patch);
}

void patch_end_arch(void)
{
	struct patch_struct **it, *patch;

	/* Make sure that everyone see the locks on the regions. */
	sync_cores();

	buf_for_each(it, patches_list) {

		patch = *it;

		switch (patch->arch.algo) {
		case ARCH_ALGO_FIT:
			replace_body(patch);
			break;
		}
	}

	/* Make sure everyone see the change in the regions before unlocking. */
	sync_cores();

	buf_for_each(it, patches_list) {

		patch = *it;

		switch (patch->arch.algo) {
		case ARCH_ALGO_FIT:
			store_jmp(patch);
			break;
		}
	}

	buf_del(patches_list);
}

void unpatch_begin_arch(void)
{
	buf_new(patches_list);
}

void unpatch_arch(struct patch_struct *patch)
{
	switch (patch->arch.algo) {
	case ARCH_ALGO_FIT:
		store_trap(patch);
		break;
	}

	buf_push(patches_list, &patch);
}

void unpatch_end_arch(void)
{
	struct patch_struct **it, *patch;

	/* Make sure everyone see the lock on the regions. */
	sync_cores();

	/* Restoring the offset of jump to its original content. */
	buf_for_each(it, patches_list) {

		patch = *it;

		switch (patch->arch.algo) {
		case ARCH_ALGO_FIT:
			restore_body(patch);
			break;
		}
	}

	/* Make sure everyone see the change in the regions before unlocking. */
	sync_cores();

	/* Release the lock and untag the trampoline. */
	buf_for_each(it, patches_list) {

		patch = *it;

		struct trampoline_info *tinfo;
		size_t text_size;

		switch (patch->arch.algo) {
		case ARCH_ALGO_FIT:
			restore_head(patch);
			break;
		}

		static_assert(sizeof(trampoline_text) == sizeof(trampoline_leaf_text),
			      "Trampoline's size not matching.");

		text_size = array_size(trampoline_text);

		tinfo = cast(void*, patch->wr_trampoline + text_size);

		tinfo->tag = 0;
	}

	/*
	 * Signal everyone that we're about to reclaim some trampoline.
	 *
	 * The reclamation is actually done in drop_patch().
	 */
	sync_rseq();

	buf_del(patches_list);
}

static patch_err patch_fit_insn(const struct patch_tp *tp, struct patch_struct *patch)
{
	struct patch_insn *insn;
	uptr olx_k;

	insn = &patch->orig_insns[0];

	copy_patch_insn(insn, &tp->insns[tp->func_off]);

	patch->orig_insns_count = 1;

	insn->olx_offset = 0;
	patch->arch.algo = ARCH_ALGO_FIT;

	if (patch->post_probe) {

		if (patch->arch.flags & X86_64_LEAF_FUNC) {
			olx_k = cast(uptr, &leaf_post_handler);
		} else {
			olx_k = cast(uptr, &generic_post_handler);
		}
		patch->post_probe_k = insn->address + insn->size;
	} else {
		olx_k = insn->address + insn->size;
	}

	make_olx(patch->arch.flags,
		 &tp->insns[tp->func_off],
		 patch->orig_insns_count,
		 olx_k,
		 &patch->olx_entry);

	return PATCH_OK;
}

static void annotate_patch(const struct patch_tp *tp, struct patch_struct *patch)
{
	bool is_leaf;

	is_leaf = true;
	for (size_t i=0; i<tp->insns_cnt; ++i) {

		cs_detail *detail;

		detail = tp->insns[i].detail;

		assert(detail);

		for (size_t gi=0; gi<detail->groups_count; ++gi) {
			if (CS_GRP_CALL == detail->groups[gi]) {
				is_leaf = false;
				goto out;
			}
		}
	}
out:
	if (is_leaf) {
		patch->arch.flags |= X86_64_LEAF_FUNC;
	}
}

static patch_err do_make_patch_arch(const struct patch_tp *tp,
				    struct patch_struct *patch)
{
	patch_err ret;
	cs_insn *insn;
	u8 endbr64[] = { 0xf3, 0x0f, 0x1e, 0xfa };

	annotate_patch(tp, patch);

	insn = &tp->insns[tp->func_off];

	if ((insn->size == sizeof(endbr64) )&&
	    (0 == memcmp(tp->insns[tp->func_off].bytes, endbr64, sizeof(endbr64)))) {
		ret = PATCH_EFAIL;
	} else if (tp->insns[tp->func_off].size >= CALL_INSN_SIZE) {
		ret = patch_fit_insn(tp, patch);
	} else {
		err_push("do_make_patch_arch [%s %s]",
			 tp->insns[tp->func_off].mnemonic,
			 tp->insns[tp->func_off].op_str);
		ret = PATCH_EFAIL;
	}

	return ret;
}

patch_err make_patch_arch(struct patch_tp *tp, struct patch_struct *patch)
{
	patch_err ret;

	ret = PATCH_EFAIL;

	if (tp->flags & PATCH_FENTRY) {
		for (size_t i=0; i<tp->insns_cnt; ++i) {
			tp->func_off = i;
			tp->addr     = tp->insns[i].address;
			ret = do_make_patch_arch(tp, patch);
			if (PATCH_OK == ret) {
				break;
			}
		}
	} else {
		ret = do_make_patch_arch(tp, patch);
	}

	if (PATCH_OK == ret) {

		struct trampoline_info info = {
			.olx_addr   = patch->olx_entry.begin,
			.probe      = tp->probe,
			.post_probe = tp->post_probe,
			.olx_size   = patch->olx_entry.size,
		};

		size_t total_size;
		struct jmp_pattern pattern;
		u8 *text;
		size_t text_size;
		size_t alignment;

		if (patch->arch.flags & X86_64_LEAF_FUNC) {
			text         = trampoline_leaf_text;
			text_size    = sizeof(trampoline_leaf_text);
			alignment    = 1;
			info.tag     = tp->addr;
		} else {
			text         = trampoline_text;
			text_size    = sizeof(trampoline_text);
			info.tag     = tp->addr;
			alignment    = 6;
		}

		info.post_probe_pc_offset = 0;

		for (size_t i=0; i<patch->orig_insns_count; ++i) {
			info.post_probe_pc_offset += patch->orig_insns[i].size;
		}

		info.user_data = patch->user_data;

		total_size = text_size + sizeof(struct trampoline_info);

		total_size += (cache_l1_size - (total_size % cache_l1_size));

		for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
			pattern.bytes[i].type = PATTERN_ANY;
		}

		/*
		 * Acquire trampoline that must be aligned on cache boundary to
		 * avoid false sharing.
		 */
		ret = acquire_trampoline(cast(void*, tp->addr + CALL_INSN_SIZE),
					 &pattern,
					 &patch->wr_trampoline,
					 &patch->trampoline);

		if (ret != PATCH_OK) {
			err_push("Can't acquire trampoline");
			goto out;
		}

		ptrdiff_t off;
		s32 jmp_offset;
		uint handler_tag;

		if (patch->arch.flags & X86_64_LEAF_FUNC) {
			handler_tag = HANDLER_LEAF;
		} else {
			handler_tag = HANDLER_GENERIC;
		}

		{
			uptr after_jmp = (patch->trampoline +
					  text_size -
					  alignment);

			offset_to_trampoline_handler(cast(void*, after_jmp),
						     handler_tag, &off);
		}

		/* TODO: Check that off can fit in 32 bits value */
		jmp_offset = off;

		memcpy(cast(void*, patch->wr_trampoline), text, text_size);

		/* TODO: This needs to be atomic! */
		{
			uptr jmp_rel = (patch->wr_trampoline +
					text_size -
					ARCH_JMP_PATTERN_BYTE_CNT -
					alignment);
			memcpy(cast(void*, jmp_rel),
			       &jmp_offset, sizeof(jmp_offset));
		}

		{
			struct trampoline_info *dst;
			void *raw_tag;

			dst = cast(void*, patch->wr_trampoline) + text_size;

			/* Write body of trampoline descriptor first. */
			dst->probe                = info.probe;
			dst->post_probe           = info.post_probe;
			dst->user_data            = info.user_data;
			dst->olx_addr             = info.olx_addr;
			dst->post_probe_pc_offset = info.post_probe_pc_offset;
			dst->olx_size             = info.olx_size;

			/*
			 * We need to tag the trampoline after everything has
			 * been done.
			 *
			 * NOTE!  We know that &dst->tag is correctly aligned.
			 * However, the compiler does not.  Some compilers --
			 * such as clang -- will not assume the correct
			 * alignment and will instead of doing a simple xchg, do
			 * a call to __atomic_store_8.
			 */
			raw_tag = cast(void*, &dst->tag);
			__atomic_store_n(cast(u64*, raw_tag), info.tag, __ATOMIC_SEQ_CST);
		}

	} else {
		err_push("All patching algorithms failed");
	}
out:
	return ret;
}

int drop_patch_arch( struct patch_struct *patch)
{
	if (patch->trampoline) {
		release_trampoline(cast(void*, patch->trampoline));
	}

	if (patch->olx_entry.size > 0) {
		fini_olx_entry(&patch->olx_entry);
	}

	return 0;
}

