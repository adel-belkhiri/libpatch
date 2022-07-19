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
		1 :
		6);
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

	info.tag = patch_origin(patch) + patch->arch.nop_pad;
	info.post_probe_pc_offset = patch_size(patch);

	info.user_data = patch->tp.user_data;

	total_size = sizeof(trampoline_text) + sizeof(struct trampoline_info);

	total_size += (cache_l1_size - (total_size % cache_l1_size));


	if (is_patch_fentry(patch)) {
		handler_tag = HANDLER_FENTRY;
	}
	else if (is_patch_leaf(patch)) {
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
		if (is_patch_leaf(patch)) {
			if (is_patch_fentry(patch)) {
				olx_k = cast(uptr, &fentry_post_handler);
			} else {
				olx_k = cast(uptr, &leaf_post_handler);
			}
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

static bool is_insn_branch(const cs_insn *insn)
{
	cs_detail *detail;

	detail = insn->detail;

	assert(detail);

	for (size_t gi=0; gi<detail->groups_count; ++gi) {

		switch (detail->groups[gi]) {
		case CS_GRP_JUMP:
		case CS_GRP_CALL:
		case CS_GRP_RET:
		case CS_GRP_BRANCH_RELATIVE:
			return true;
		}
	}

	return false;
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

static patch_err try_fit(struct patch_struct *patch)
{
	struct jmp_pattern pattern;
	cs_insn *insn;
	patch_err err;

	insn = patch_insn(patch, 0);

	if (insn->size < CALL_INSN_SIZE) {
		err = PATCH_EFAIL;
		goto out;
	}

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	patch->region_insns_cnt = 1;

	patch->arch.algo = ARCH_ALGO_FIT;

	err = try_acquire_trampoline(patch, &pattern, 0);

	if (PATCH_OK != err) {
		drop_patch_arch(patch);
	}
out:
	return err;
}

static s8 fix_bytes[] = { 0xcc, 0x6, 0x7, 0xe, 0x16, 0x17, 0x1e, 0x1f, 0x27, 0x2f, 0x37, 0x3f, 0x60, 0x61, 0x62 };

static patch_err do_try_alias(struct patch_struct *patch, size_t padding)
{
	patch_err err;
	struct jmp_pattern pattern;
	size_t k;
	size_t i, max_i;
	bool has_branch;

	err   = PATCH_EFAIL;
	k     = 0;
	max_i = patch->tp.dfunc->insns_cnt - patch->tp.func_off;

	/* Any bytes for first instruction. */
	assert(patch_insn(patch, 0)->size >= padding + 1U);
	for (size_t j=0; j<patch_insn(patch, 0)->size - padding - 1U; ++j) {
		assert(k < ARCH_JMP_PATTERN_BYTE_CNT);
		pattern.bytes[k++].type = PATTERN_ANY;
	}

	if (max_i > MAX_REGION_INSN) {
		max_i = MAX_REGION_INSN;
	}

	patch->region_insns_cnt = 1;

	/* Fix for next instructions. */
	has_branch = is_insn_branch(patch_insn(patch, 0));
	for (i=1; i<max_i && !has_branch; ++i) {

		cs_insn *insn = patch_insn(patch, i);

		++patch->region_insns_cnt;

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

		has_branch |= is_insn_branch(insn);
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
	size_t total_size;
	struct jmp_pattern pattern;
	patch_err err;
	bool has_branch;
	size_t max_i;

	err                     = PATCH_EFAIL;
	patch->region_insns_cnt = 1;
	total_size              = patch_insn(patch, 0)->size - padding;
	max_i                   = patch->tp.dfunc->insns_cnt - patch->tp.func_off;

	if (max_i > MAX_REGION_INSN) {
		max_i = MAX_REGION_INSN;
	}

	has_branch = is_insn_branch(patch_insn(patch, 0));

	for (size_t i=1; i<max_i && !has_branch; ++i) {

		cs_insn *insn = patch_insn(patch, i);

		total_size += insn->size;

		patch->region_insns_cnt += 1;

		if (total_size >= CALL_INSN_SIZE) {
			goto okay;
		}

		has_branch |= is_insn_branch(insn);
	}

	goto out;
okay:

	/* Creating pattern. */
	size_t k=0;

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

	for (size_t padding=0; padding<patch_insn(patch, 0)->size; ++padding) {
		ret = do_try_alias(patch, padding);
		if (PATCH_OK == ret) {
			break;
		}
	}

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

	switch ((ret = try_fit(patch))) {
	case PATCH_OK:
		goto okay;
	case PATCH_ETRAMP:
		goto fail;
	default:
		goto alias;
	}

alias:
	switch (((ret = try_alias(patch)))) {
	case PATCH_OK:
		goto okay;
	default:
		goto punning;
	}

punning:
	switch ((ret = try_punning(patch))) {
	case PATCH_OK:
		goto okay;
	default:
		goto fail;
	}

fail:
	err_push("do_make_patch_arch [%s %s]",
		 patch_insn(patch, 0)->mnemonic,
		 patch_insn(patch, 0)->op_str);
okay:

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

	ret = check_head(patch);

	if (PATCH_OK != ret) {
		err_push("Illegal instruction in patch: [%s %s]",
			 patch_insn(patch, 0)->mnemonic,
			 patch_insn(patch, 0)->op_str);
		goto out;
	}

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

