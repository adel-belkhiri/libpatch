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

static u8 trampoline_text[] = {
	/* push %rdi */
	0x57,
	/* lea 0x0b(%rip), %rdi */
	0x48, 0x8d, 0x3d, 0x0b, 0x00, 0x00, 0x00,
	/* jmp *DISP(%rip) */
	0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	/* Alignment */
	0xcc, 0xcc, 0xcc, 0xcc, 0xcc,
};

static u8 trampoline_leaf_text[] = {
	/* lea -128(%rsp), %rsp */
	0x48, 0x8d, 0x64, 0x24, 0x80,
	/* push %rdi */
	0x57,
	/* lea 0x6(%rip), %rdi */
	0x48, 0x8d, 0x3d, 0x06, 0x00, 0x00, 0x00,
	/* jmp *DISP(%rip) */
	0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	/* Alignment */

};

static_assert(sizeof(trampoline_text) ==
	      sizeof(trampoline_leaf_text),
	      "Trampoline sizes wrong assumption");

static inline void store_byte(uptr at, u8 byte)
{
	memcpy(cast(void*, at), &byte, sizeof(u8));
}

static inline void store_patch_head(struct patch_struct *patch, u8 byte)
{
	store_byte(patch_head(patch), byte);
}

static void store_jmp(struct patch_struct *patch, uptr at)
{
	u8 opcode;

	if (is_patch_leaf(patch) && !is_patch_fentry(patch)) {
		opcode = 0xe9;
	} else {
		opcode = 0xe8;
	}

	store_byte(at, opcode);
}

static inline void lock_patch(struct patch_struct *patch)
{
	store_patch_head(patch, trap_byte);
}

static inline void unlock_patch(struct patch_struct *patch, bool original)
{
	if (original) {
		store_patch_head(patch, patch_insn(patch, 0)->bytes[0]);
	} else if (patch->arch.nop_pad > 0) {
		store_patch_head(patch, 0x90);
	} else if (ARCH_ALGO_NOP_JMP == patch->arch.algo) {
		store_byte(patch_head(patch), 0xeb);
	} else {
		store_jmp(patch, patch_head(patch));
	}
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
	void *next;
	void* tgt;
	size_t size;
	s32 jmp_tgt;
	uptr origin;
	uptr head;

	origin = patch_origin(patch);
	head   = patch_head(patch);

	/*
	 * We're padding our jump.  So we need to write the jump instruction
	 * now.
	 */
	if (patch->arch.nop_pad > 0) {
		/* We're going to set the last pad when unlocking. */
		memset(cast(void*, head + 1), 0x90, patch->arch.nop_pad - 1);
		store_jmp(patch, head + patch->arch.nop_pad);
		origin += patch->arch.nop_pad;
		head   += patch->arch.nop_pad;
	}

	next = cast(void*, origin + CALL_INSN_SIZE);
	tgt  = cast(void*, patch->trampoline);

	jmp_tgt = tgt - next;

	if (!can_reach(patch, tgt)) {
		panic("Can't reach patch trampoline");
	}

	/* Store offset. */
	memcpy(cast(void*, head + 1), &jmp_tgt, sizeof(jmp_tgt));

	size = patch_size(patch);

	assert(size >= CALL_INSN_SIZE + patch->arch.nop_pad);

	size -= CALL_INSN_SIZE + patch->arch.nop_pad;

	/* Fill the rest with int3 so we can correcty disassemble again. */
	memset(cast(void*, head + CALL_INSN_SIZE), 0xcc, size);
}

static void replace_body_first(struct patch_struct *patch)
{
	uptr origin;
	uptr head;
	void *next;
	void* tgt;
	size_t size;
	s32 jmp_tgt;

	origin = patch_origin(patch);
	head   = patch_head(patch);
	size   = patch_insn(patch, 0)->size - 1;

	if (patch->arch.nop_pad > 0) {
		memset(cast(void*, head + 1), 0x90, patch->arch.nop_pad - 1);

		store_jmp(patch, head + patch->arch.nop_pad);

		origin += patch->arch.nop_pad;
		head   += patch->arch.nop_pad;

		assert(size >= patch->arch.nop_pad);
		size -= patch->arch.nop_pad;
	}

	next = cast(void*, origin + CALL_INSN_SIZE);
	tgt  = cast(void*, patch->trampoline);

	jmp_tgt = tgt - next;

	if (!can_reach(patch, tgt)) {
		panic("Can't reach patch trampoline");
	}

	assert(size < sizeof(jmp_tgt));
	memcpy(cast(void*, head) + 1, &jmp_tgt, size);
}

static void replace_body_nop_jmp(struct patch_struct *patch)
{
	store_byte(patch_head(patch) + 1,
		   patch->arch.nop_off);

	/* FIXME CRITICAL: Need to lock and membarrier before. */
	if (patch->region_insns_cnt > 1) {
		memset(cast(void*, patch_head(patch) + 2),
		       0xcc,
		       patch_insn(patch, 1)->size - 1);
	}
}

static void replace_body_nop_jmp_fit(struct patch_struct *patch)
{
	s32 jmp_tgt;
	uptr head, origin;
	void *next, *tgt;

	assert(1 == patch->region_insns_cnt);
	assert(patch->tp.func_off == patch->tp.dfunc->insns_cnt - 1);

	head    = patch_head(patch);
	origin  = patch_origin(patch);
	next    = cast(void*, origin + CALL_INSN_SIZE);
	tgt     = cast(void*, patch->trampoline);
	jmp_tgt = tgt - next;

	if (!can_reach(patch, tgt)) {
		panic("Can't reach patch trampoline");
	}

	memcpy(cast(void*, head + 1), &jmp_tgt, sizeof(jmp_tgt));
}

static void restore_body(struct patch_struct *patch)
{
	uptr origin = patch_origin(patch);
	uptr head   = patch_head(patch);

	/* First instruction keep lock. */
	memcpy(cast(void*, head + 1),
	       &patch_insn(patch, 0)->bytes[1],
	       patch_insn(patch, 0)->size - 1);

	/* Restore original body. */
	for (size_t i=1; i<patch->region_insns_cnt; ++i) {

		ptrdiff_t diff;

		diff = patch_insn(patch, i)->address - origin;

		assert(diff > 0);

		memcpy(cast(void*, head + diff),
		       &patch_insn(patch, i)->bytes,
		       patch_insn(patch, i)->size);
	}
}

static void restore_body_first(struct patch_struct *patch)
{
	cs_insn *insn;

	insn = patch_insn(patch, 0);

	/* Remove offset. */
	memcpy(cast(void*, patch_head(patch) + 1),
	       &insn->bytes[1], insn->size - 1);
}

static void restore_body_nop_jmp(struct patch_struct *patch)
{
	if (1 == patch->region_insns_cnt) {
		store_byte(patch_head(patch) + 1,
			   patch_insn(patch, 0)->bytes[1]);
	} else {
		memcpy(cast(void*, patch_head(patch) + 1),
		       patch_insn(patch, 1)->bytes,
		       patch_insn(patch, 1)->size);
	}
}

static void restore_body_nop_jmp_fit(struct patch_struct *patch)
{
	uptr head;

	assert(1 == patch->region_insns_cnt);
	assert(patch->tp.func_off == patch->tp.dfunc->insns_cnt - 1);
	assert(patch_size(patch) == patch_insn(patch, 0)->size);

	head = patch_head(patch);

	memcpy(cast(void*, head + 1),
	       patch_insn(patch, 0)->bytes,
	       patch_size(patch) - 1);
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
	lock_patch(patch);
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
		case ARCH_ALGO_PUNNING:
			replace_body(patch);
			break;
		case ARCH_ALGO_ALIAS:
			replace_body_first(patch);
			break;
		case ARCH_ALGO_NOP_JMP:
			replace_body_nop_jmp(patch);
			break;
		case ARCH_ALGO_NOP_JMP_FIT:
			replace_body_nop_jmp_fit(patch);
			break;
		}
	}

	/* Make sure everyone see the change in the regions before unlocking. */
	sync_cores();

	buf_for_each(it, patches_list) {
		unlock_patch(*it, false);
	}

	buf_del(patches_list);
}

void unpatch_begin_arch(void)
{
	buf_new(patches_list);
}

void unpatch_arch(struct patch_struct *patch)
{
	lock_patch(patch);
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
		case ARCH_ALGO_PUNNING:
			restore_body(patch);
			break;
		case ARCH_ALGO_ALIAS:
			restore_body_first(patch);
			break;
		case ARCH_ALGO_NOP_JMP:
			restore_body_nop_jmp(patch);
			break;
		case ARCH_ALGO_NOP_JMP_FIT:
			restore_body_nop_jmp_fit(patch);
			break;
		}
	}

	/* Make sure everyone see the change in the regions before unlocking. */
	sync_cores();

	/* Release the lock and untag the trampoline. */
	buf_for_each(it, patches_list) {

		patch = *it;

		struct trampoline_info *tinfo;

		unlock_patch(patch, true);

		tinfo = cast(void*,
			     patch->wr_trampoline + sizeof(trampoline_text));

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

static size_t patch_trampoline_alignment(const struct patch_struct *patch)
{
	return (is_patch_leaf(patch) && !is_patch_fentry(patch) ?
		0 :
		5);
}

static u8 *patch_trampoline_text(const struct patch_struct *patch)
{
	return (is_patch_leaf(patch) && !is_patch_fentry(patch) ?
		trampoline_leaf_text :
		trampoline_text);
}

static patch_err try_acquire_trampoline(struct patch_struct *patch,
					struct jmp_pattern *pattern,
					size_t origin_offset)
{
	patch_err ret;
	void *base;

	base = cast(void*, (patch_origin(patch) +
			    origin_offset +
			    CALL_INSN_SIZE));

	ret = acquire_trampoline(base,
				 pattern,
				 &patch->wr_trampoline,
				 &patch->trampoline);

	if (ret != PATCH_OK) {
		patch->trampoline         = 0;
		patch->wr_trampoline      = 0;
		err_push("Can't acquire trampoline");
	}

	return ret;
}

static void fill_trampoline(struct patch_struct *patch)
{
	ptrdiff_t off;
	s32 jmp_offset;
	uint handler_tag;
	u8 *text;
	size_t total_size;

	struct trampoline_info info = {
		.olx_addr   = patch->olx_entry.begin,
		.probe      = patch->tp.probe,
		.post_probe = patch->tp.post_probe,
		.olx_size   = patch->olx_entry.qword_cnt,
	};

	if (ARCH_ALGO_NOP_JMP == patch->arch.algo) {
		info.tag = patch_origin(patch) + 2 + patch->arch.nop_off;
		info.post_probe_pc_offset = (patch_origin(patch) + patch_size(patch)) - info.tag;
		info.real_pc_off = patch_origin(patch) - info.tag;
	} else {
		info.tag = patch_origin(patch) + patch->arch.nop_pad;
		info.post_probe_pc_offset = patch_size(patch);
		info.real_pc_off = 0;
	}

	info.user_data = patch->tp.user_data;

	total_size = sizeof(trampoline_text) + sizeof(struct trampoline_info);

	total_size += (cache_l1_size - (total_size % cache_l1_size));

	if (is_patch_fentry(patch)) {
		handler_tag = HANDLER_FENTRY;
	} else if (is_patch_leaf(patch)) {
		handler_tag = HANDLER_LEAF;
	} else {
		handler_tag = HANDLER_GENERIC;
	}

	text = patch_trampoline_text(patch);

	{
		uptr after_jmp = (patch->trampoline +
				  sizeof(trampoline_text) -
				  patch_trampoline_alignment(patch));

		offset_to_trampoline_handler(cast(void*, after_jmp),
					     handler_tag, &off);
	}

	/* TODO: Check that off can fit in 32 bits value */
	jmp_offset = off;

	memcpy(cast(void*, patch->wr_trampoline), text,
	       sizeof(trampoline_text));

	/* TODO: This needs to be atomic! */
	{
		uptr jmp_rel = (patch->wr_trampoline +
				sizeof(trampoline_text) -
				ARCH_JMP_PATTERN_BYTE_CNT -
				patch_trampoline_alignment(patch));
		memcpy(cast(void*, jmp_rel),
		       &jmp_offset, sizeof(jmp_offset));
	}

	{
		struct trampoline_info *dst;
		void *raw_tag;

		dst = (cast(void*, patch->wr_trampoline) +
		       sizeof(trampoline_text));

		/* Write body of trampoline descriptor first. */
		dst->probe                = info.probe;
		dst->post_probe           = info.post_probe;
		dst->user_data            = info.user_data;
		dst->olx_addr             = info.olx_addr;
		dst->post_probe_pc_offset = info.post_probe_pc_offset;
		dst->real_pc_off          = info.real_pc_off;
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
}

static void make_patch_olx(struct patch_struct *patch)
{
	uptr olx_k;

	if (patch->tp.post_probe) {
		if (is_patch_fentry(patch)) {
			olx_k = patch_end(patch);
		} else if (is_patch_leaf(patch)) {
			olx_k = cast(uptr, &leaf_post_handler);
		} else {
			olx_k = cast(uptr, &generic_post_handler);
		}
		patch->post_probe_k = patch_end(patch);
	} else {
		olx_k = patch_end(patch);
	}

	make_olx(!is_patch_fentry(patch) && is_patch_leaf(patch),
		 patch_insns(patch),
		 patch->region_insns_cnt,
		 olx_k,
		 patch->olx_offsets,
		 &patch->olx_entry);
}

static bool is_insn_bb_entry(const struct patch_struct *patch, size_t i)
{
	size_t *bb_entry;

	i += patch->tp.func_off;

	buf_for_each(bb_entry, patch->tp.dfunc->arch.bb_entries) {
		if (*bb_entry == i) {
			return true;
		}
	}

	return false;
}

static void compute_patch_window(struct patch_struct *patch, size_t nop_pad)
{
	size_t i, max_i, total_size;

	max_i = patch->tp.dfunc->insns_cnt - patch->tp.func_off;

	if (max_i > MAX_REGION_INSN) {
		max_i = MAX_REGION_INSN;
	}

	patch->region_insns_cnt = 1;

	total_size = patch_insn(patch, 0)->size - nop_pad;

	for (i=1; i<max_i && total_size < CALL_INSN_SIZE; ++i) {
		total_size += patch_insn(patch, i)->size;
	}

	patch->region_insns_cnt = i;

	assert(patch_size(patch) == total_size + nop_pad);
}

static patch_err try_fit(struct patch_struct *patch)
{
	struct jmp_pattern pattern;
	patch_err err;

	if ((1 != patch->region_insns_cnt) ||
	    (patch_size(patch) < CALL_INSN_SIZE)) {
		err = PATCH_EFAIL;
		goto out;
	}

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	err = try_acquire_trampoline(patch, &pattern, 0);

	if (PATCH_OK == err) {
		patch->arch.algo = ARCH_ALGO_FIT;
	}
out:
	return err;
}

static s8 fix_bytes[] = { 0xcc, 0x6, 0x7, 0xe, 0x16, 0x17, 0x1e, 0x1f, 0x27, 0x2f, 0x37, 0x3f, 0x60, 0x61, 0x62 };

static patch_err do_try_nop_jmp_fit(struct patch_struct *patch)
{
	struct jmp_pattern pattern;
	uptr nop_begin;
	size_t nop_size;
	patch_err err;

	/* Is there a hole between the end of this function and the next? */
	err = dwarf_acquire_hole(patch_origin(patch) + 1,
				 CALL_INSN_SIZE - patch_size(patch),
				 &nop_begin, &nop_size);

	if (PATCH_OK != err) {
		goto out;
	}

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	err = try_acquire_trampoline(patch, &pattern, 0);

	if (PATCH_OK == err) {
		patch->arch.algo      = ARCH_ALGO_NOP_JMP_FIT;
		patch->arch.nop_pad   = 0;
		patch->arch.nop_off   = 0;
		patch->arch.nop_begin = nop_begin;
		patch->arch.nop_size  = nop_size;
	} else {
		dwarf_release_hole(nop_begin, nop_size);
	}
out:
	return err;
}

static patch_err try_nop_jmp_fit(struct patch_struct *patch)
{
	patch_err err;

	err = PATCH_EFAIL;

	if ((1 == patch->region_insns_cnt) &&
	    (patch->tp.func_off == patch->tp.dfunc->insns_cnt -1 )) {
		err = do_try_nop_jmp_fit(patch);
	}

	return err;
}

static patch_err try_nop_jmp(struct patch_struct *patch)
{
	patch_err err;
	size_t nop_size;
	uptr nop_begin;
	uptr base;
	uptr target;
	s16 off;
	s32 big_off;
	size_t region_insns_cnt;
	struct jmp_pattern pattern;
	struct wxe_addr tgt_addr;
	size_t left;

	err = PATCH_EFAIL;
	region_insns_cnt = 1;
	base = patch_origin(patch) + 2;

	/* Our single instruction is large enough. */
	if (patch_insn(patch, 0)->size >= 2) {
		goto fit;
	}

	left = (patch->tp.dfunc->insns_cnt - patch->tp.func_off) - 1;

	if (left < 1) {
		goto out;
	}

	region_insns_cnt = 2;

	if (patch->tp.dfunc->arch.has_indirect_jump ||
	    is_insn_bb_entry(patch, 1)) {

		/* Alias */
		off    = patch_insn(patch, 1)->bytes[0];
		target = base + off;
		err    = dwarf_acquire_hole(target, CALL_INSN_SIZE, &nop_begin, &nop_size);

		if (PATCH_OK == err){
			goto found_hole;
		}

		/* Punning */
		for (size_t i=0; i<array_size(fix_bytes); ++i) {
			off    = fix_bytes[i];
			target = base + off;
			err    = dwarf_acquire_hole(target, CALL_INSN_SIZE, &nop_begin, &nop_size);
			if (PATCH_OK == err) {
				goto found_hole;
			}
		}
	}  else {
		goto fit;
	}

	goto out;
fit:
	for (off=-128; off<128; ++off) {
		target = base + off;
		err    = dwarf_acquire_hole(target, CALL_INSN_SIZE, &nop_begin, &nop_size);
		if (PATCH_OK == err) {
			goto found_hole;
		}
	}

	goto out;

found_hole:

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	err = acquire_trampoline(cast(void*, target + CALL_INSN_SIZE),
				 &pattern,
				 &patch->wr_trampoline,
				 &patch->trampoline);

	if (PATCH_OK != err) {
		dwarf_release_hole(nop_begin, nop_size);
		goto out;
	}

	big_off = patch->trampoline - target - CALL_INSN_SIZE;

	tgt_addr.ex = cast(void*, target);

	/* FIXME */
	if (!wxe_fill_writable(&tgt_addr)) {
		panic("W^X error");
	}

	memset(cast(void*, tgt_addr.wr - (target - nop_begin)),
	       0xcc,
	       target - nop_begin);

	store_jmp(patch, cast(uptr, tgt_addr.wr));
	memcpy(cast(void*, tgt_addr.wr + 1), &big_off, sizeof(big_off));

	patch->arch.algo      = ARCH_ALGO_NOP_JMP;
	patch->arch.nop_pad   = 0;
	patch->arch.nop_off   = off;
	patch->arch.nop_begin = nop_begin;
	patch->arch.nop_size  = nop_size;
	patch->region_insns_cnt = region_insns_cnt;
out:
	return err;
}

static patch_err do_try_alias(struct patch_struct *patch, size_t padding)
{
	patch_err err;
	struct jmp_pattern pattern;
	size_t k;

	err = PATCH_EFAIL;
	k   = 0;

	/* Any bytes for first instruction. */
	assert(patch_insn(patch, 0)->size >= padding + 1U);
	for (size_t j=0; j<patch_insn(patch, 0)->size - padding - 1U; ++j) {
		assert(k < ARCH_JMP_PATTERN_BYTE_CNT);
		pattern.bytes[k++].type = PATTERN_ANY;
	}

	for (size_t i=1; i<patch->region_insns_cnt; ++i) {

		cs_insn *insn = patch_insn(patch, i);

		for (size_t j=0; j<insn->size; ++j) {

			assert(k < ARCH_JMP_PATTERN_BYTE_CNT);

			pattern.bytes[k].type      = PATTERN_FIX;
			pattern.bytes[k].bytes_cnt = 1;
			pattern.bytes[k].any_of    = cast(s8*, &insn->bytes[j]);
			++k;

			if (k == ARCH_JMP_PATTERN_BYTE_CNT) {
				goto good_pattern;
			}
		}
	}

	goto bad_pattern;

good_pattern:
	err = try_acquire_trampoline(patch, &pattern, padding);

	if (PATCH_OK == err) {
		patch->arch.algo    = ARCH_ALGO_ALIAS;
		patch->arch.nop_pad = padding;
	}

bad_pattern:
	return err;
}

static patch_err do_try_punning(struct patch_struct *patch, size_t padding)
{
	struct jmp_pattern pattern;
	patch_err err;
	size_t k;

	err = PATCH_EFAIL;

	compute_patch_window(patch, padding);

	if (patch_size(patch) - padding < CALL_INSN_SIZE) {
		goto out;
	}

	/* Creating pattern. */
	k = 0;

	/* First instruction is any. */
	for (size_t j=0; j<patch_insn(patch, 0)->size - padding - 1U; ++j) {
		assert(k < ARCH_JMP_PATTERN_BYTE_CNT);
		pattern.bytes[k++].type = PATTERN_ANY;
	}

	/* Head is fix for first byte of each instruction. */
	for (size_t i=1; i<patch->region_insns_cnt; ++i) {

		cs_insn *insn;
		size_t consume;

		insn = patch_insn(patch, i);

		if (!patch->tp.dfunc->arch.has_indirect_jump &&
		    !is_insn_bb_entry(patch, i)) {
			consume = insn->size;
			goto consume;
		}

		pattern.bytes[k].type      = PATTERN_FIX;
		pattern.bytes[k].any_of    = fix_bytes;
		pattern.bytes[k].bytes_cnt = array_size(fix_bytes);
		++k;

		consume = insn->size - 1U;

	consume:
		if (consume > ARCH_JMP_PATTERN_BYTE_CNT - k) {
			consume = ARCH_JMP_PATTERN_BYTE_CNT - k;
		}

		for (size_t j=0; j<consume; ++j) {
			assert(k < ARCH_JMP_PATTERN_BYTE_CNT);
			pattern.bytes[k++].type = PATTERN_ANY;
		}
	}

	err = try_acquire_trampoline(patch, &pattern, padding);

	if (PATCH_OK == err) {
		patch->arch.algo    = ARCH_ALGO_PUNNING;
		patch->arch.nop_pad = padding;
	}
out:
	return err;
}

static patch_err try_alias(struct patch_struct *patch)
{
	patch_err ret;

	ret = PATCH_EFAIL;

	if (patch_size(patch) < CALL_INSN_SIZE) {
		goto out;
	}

	for (size_t padding=0; padding<patch_insn(patch, 0)->size; ++padding) {
		ret = do_try_alias(patch, padding);
		if (PATCH_OK == ret) {
			break;
		}
	}
out:
	return ret;
}
static patch_err try_punning(struct patch_struct *patch)
{
	patch_err ret;

	ret = PATCH_EFAIL;

	for (size_t padding=0; padding<patch_insn(patch, 0)->size; ++padding) {
		ret = do_try_punning(patch, padding);
		if (PATCH_OK == ret) {
			break;
		}
	}

	return ret;
}

static patch_err do_make_patch_arch(struct patch_struct *patch)
{
	patch_err ret;

	ret = PATCH_EFAIL;

	switch ((ret = try_fit(patch))) {
	case PATCH_OK:
		goto out;
	case PATCH_ETRAMP:
		goto fail;
	default:
	}

	switch ((ret = try_nop_jmp_fit(patch))) {
	case PATCH_OK:
		goto out;
	case PATCH_ETRAMP:
		goto fail;
	default:
	}

	switch ((ret = try_nop_jmp(patch))) {
	case PATCH_OK:
		goto out;
	default:
	}

	switch (((ret = try_alias(patch)))) {
	case PATCH_OK:
		goto out;
	default:
	}

	/*
	 * NOTE!  This is reseting the patch window.  Do not move this around!
	 */
	switch ((ret = try_punning(patch))) {
	case PATCH_OK:
		goto out;
	default:
	}

fail:
	err_push("do_make_patch_arch [%s %s]",
		 patch_insn(patch, 0)->mnemonic,
		 patch_insn(patch, 0)->op_str);
out:
	return ret;
}

static patch_err check_head(const struct patch_struct *patch)
{
	u8 endbr64[] = { 0xf3, 0x0f, 0x1e, 0xfa };
	cs_insn *insn;

	insn = patch_insn(patch, 0);

	return ((insn->size == sizeof(endbr64)) &&
		(0 == memcmp(insn->bytes, endbr64, sizeof(endbr64)))) ?
		PATCH_EFAIL :
		PATCH_OK;
}

patch_err make_patch_arch(struct patch_struct *patch)
{
	patch_err ret;

	ret = PATCH_EFAIL;

	if (PATCH_OK != check_head(patch)) {
		err_push("Illegal instruction in patch: [%s %s]",
			 patch_insn(patch, 0)->mnemonic,
			 patch_insn(patch, 0)->op_str);
		goto out;
	}

	compute_patch_window(patch, 0);

	ret = do_make_patch_arch(patch);

	if (PATCH_OK == ret) {
		make_patch_olx(patch);
		fill_trampoline(patch);
	} else {
		err_push("All patching algorithms failed");
	}
out:
	return ret;
}

int drop_patch_arch( struct patch_struct *patch)
{
	patch_err err;

	/*
	 * FIXME CRITICAL: This is not okay for case ARCH_ALGO_NOP_JMP!
	 *
	 * A thread could be in intermediate trampoline that is been reused.
	 * The result is undefined behavior!
	 *
	 * What we need to do instead is to do the same as with leaf's
	 * trampoline.  ptrace!
	 */
	switch (patch->arch.algo) {
	case ARCH_ALGO_NOP_JMP:
	case ARCH_ALGO_NOP_JMP_FIT:

		err = dwarf_release_hole(patch->arch.nop_begin,
					 patch->arch.nop_size);

		if (unlikely(PATCH_OK != err)) {
			panic("Incoherence when releasing NOP hole");
		}
	default:
	}

	if (patch->trampoline) {
		release_trampoline(cast(void*, patch->trampoline));
		patch->trampoline = 0;
	}

	if (patch->olx_entry.qword_cnt > 0) {
		xfree(cast(void*, patch->olx_entry.begin));
		patch->olx_entry.begin     = 0;
		patch->olx_entry.qword_cnt = 0;
	}

	return 0;
}
