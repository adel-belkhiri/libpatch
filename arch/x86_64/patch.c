/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/reg.h>

#include <libunwind-ptrace.h>

#include "core/internal.h"
#include "utils/buf.h"

static u8 trampoline_fentry_text[] = {
	/* push %rdi */
	0x57,
	/* lea DISP(%rip), %rdi */
	0x48, 0x8d, 0x3d, 0x00, 0x00, 0x00, 0x00,
	/* call *DISP(%rip) */
	0xff, 0x15, 0x00, 0x00, 0x00, 0x00,
};

static u8 trampoline_generic_text[] = {
	/* lea -128(%rsp), %rsp */
	0x48, 0x8d, 0x64, 0x24, 0x80,
	/* push %rdi */
	0x57,
	/* lea DISP(%rip), %rdi */
	0x48, 0x8d, 0x3d, 0x00, 0x00, 0x00, 0x00,
	/* call *DISP(%rip) */
	0xff, 0x15, 0x00, 0x00, 0x00, 0x00,
};

static void sync_cores(void)
{
	if (unlikely(membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED_SYNC_CORE, 0, 0) < 0)) {
		panic("membarrier() - %m");
	}
}

static inline void store_byte(uptr at, u8 byte)
{
	memcpy(cast(void*, at), &byte, sizeof(u8));
}

static inline void store_patch_head(struct patch_struct *patch, u8 byte)
{
	store_byte(patch_head(patch), byte);
}

static void store_jmp(uptr at)
{
	store_byte(at, 0xe9);
}

static bool is_insn_patchable(cs_insn *insn)
{
#define CHECK_FOR(NAME, BYTES...)				\
	u8 NAME[] = { BYTES };					\
								\
	if (insn->size == sizeof(NAME) &&			\
	    (0 == memcmp(insn->bytes, NAME, sizeof(NAME)))) {	\
		return false;					\
	}							\

	CHECK_FOR(endbr64, 0xf3, 0x0f, 0x1e, 0xfa);

#undef CHECK_FOR
	return true;
}

static void compute_restored_region(struct patch_struct *patch)
{
	u8 *region;

	region = patch->region;
	for (size_t i=0; i<patch->region_insns_cnt; ++i) {

		cs_insn *insn = patch_insn(patch, i);

		memcpy(region, insn->bytes, insn->size);

		region += insn->size;
	}

	assert(MAX_REGION_SIZE >= region - patch->region);
}

static void compute_patched_region(struct patch_struct *patch)
{
#define JMP8  0xeb
#define JMP32 0xe9
#define NOP   0x90

	size_t k;
	size_t rest;
	s32 jmp_off;
	u8 *region;

	assert(patch_size(patch) < MAX_REGION_SIZE);

	region = patch->region;

	jmp_off = (cast(void*, patch->trampoline) -
		   cast(void*, patch_origin(patch) +
			patch->arch.nop_pad +
			CALL_INSN_SIZE));

	k = 0;
	for (k=0; k<patch->arch.nop_pad; ++k) {
		region[k] = NOP;
	}

	switch (patch->arch.algo) {
	case ARCH_ALGO_NONE:
		panic("Wrong logic");
	case ARCH_ALGO_NOP_JMP:
		region[k++] = JMP8;
		region[k++] = patch->arch.nop_off;
		break;
	case ARCH_ALGO_NOP_JMP_FIT:
		region[k++] = JMP32;
		break;
	case ARCH_ALGO_ALIAS:
		region[k++] = JMP32;
		for (size_t bi=patch->arch.nop_pad+1; bi<patch_insn_size(patch, 0); ++bi) {
			region[k++] = jmp_off & 0xff;
			jmp_off >>= 8;
		}
		for (size_t i=1; i<patch->region_insns_cnt; ++i) {
			for (size_t bi=0; bi<patch_insn_size(patch, i); ++bi) {
				region[k++] = patch_insn(patch, i)->bytes[bi];
			}
		}
		assert(k == patch_size(patch));
		break;
	case ARCH_ALGO_FIT:
	case ARCH_ALGO_PUNNING:
		region[k++] = JMP32;
		memcpy(&region[k], &jmp_off, sizeof(jmp_off));
		k += sizeof(jmp_off);
		break;
	}

	assert(k <= patch_size(patch));
	rest = patch_size(patch) - k;

	if (rest) {
		memset(&region[k], trap_byte, rest);
		k += rest;
	}

	assert(k == patch_size(patch));

#undef JMP8
#undef JMP32
}

static struct patch_struct **patches_list;

static void lock_heads(struct patch_struct *patch, size_t start, size_t upto)
{
	void *origin;
	u8 *head;

	assert(start <= upto);

	origin = cast(void*, patch_origin(patch));
	head   = cast(u8*, patch_head(patch));

	for (size_t i=start; i<upto; ++i) {

		ptrdiff_t diff;

		diff = cast(void*, patch_insn_addr(patch, i)) - origin;

		assert(diff >= 0);
		head[diff] = trap_byte;
	}
}

static void lock_other_heads(struct patch_struct *patch)
{
	lock_heads(patch, 1, patch->region_insns_cnt);
}

static void lock_first_head(struct patch_struct *patch)
{
	lock_heads(patch, 0, 1);
}

void patch_begin_arch(void)
{
	sync_cores();
	buf_new(patches_list);
}

/*
 * We start by locking in place all instructions in the patch region.  The order
 * does not matter here.
 */
void patch_arch(struct patch_struct *patch)
{
	buf_push(patches_list, &patch);
	lock_first_head(patch);
	lock_other_heads(patch);
}

static int move_out_of_regions(void *nil, pid_t tid)
{
	(void)nil;
	(void)tid;

	unw_cursor_t cur, cur_cp;
	unw_addr_space_t as;
	void *handle;
	uptr rip;

	struct patch_struct_ref *ref;
	struct patch_struct *patch;

	as     = unw_create_addr_space(&_UPT_accessors, 0);
	handle = _UPT_create(tid);

	unw_set_caching_policy(as, UNW_CACHE_NONE);
	unw_init_remote(&cur, as, handle);

	/*
	 * We are guaranteed to have been stopped by SIGSTOP.  But it's still
	 * possible to be in a signal handler.  If it's the case, then we need
	 * to wait and try again.
	 *
	 * It's also possible that we've call a function and that the return
	 * address on the stack is in the critical region.  This is okay,
	 * because the instruction is marked as a basic block entry.
	 *
	 * So really, we need to check if we're in a signal handler or if the
	 * current program counter is in a region.
	 */
	cur_cp = cur;

	do {
		unw_word_t ip;

		unw_get_reg(&cur_cp, UNW_REG_IP, &ip);

		/*
		 * We can skip if we are in our trap handler!
		 *
		 * The only danger is if the user signal handler read REG_RIP
		 * and for some reason change its content base on the old value.
		 * Like we do in on_trap().
		 */
		if (cast(unw_word_t, &on_trap) == ip) {
			goto okay;
		} else if (unw_is_signal_frame(&cur_cp) > 0) {
			cur = cur_cp;
			break;
		}
	} while (unw_step(&cur_cp) > 0);

	unw_get_reg(&cur, UNW_REG_IP, &rip);

	/* Don't need RCU since the only writer is waiting on this process. */
	ref = find_patch(rip, NULL);

	if (!ref) {
		goto okay;
	}

	patch = ref->patch;

	if (patch_origin(patch) == rip) {
		rip = patch->trampoline;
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
		assert(patch->olx.begin);
		rip = patch->olx.begin + olx_offset;
	}

	unw_set_reg(&cur, UNW_REG_IP, rip);

okay:
	_UPT_destroy(handle);
	unw_destroy_addr_space(as);

	return 0;
}

void patch_end_arch(void)
{
	struct patch_struct **it, *patch;

	if (0 == buf_cnt(patches_list)) {
		goto out;
	}

	/* So we can see the lock on the regions. */
	sync_cores();

	/*
	 * Some threads could be running the the middle of our patches.  This
	 * sounds okay at first because we've put trap at every instructions
	 * head.  However, consider what would happen if a thread get reschuled
	 * in the middle of a patch when the jump is set.  It will execute the
	 * jump offset!  Thus, it's imperative to move every threads out of the
	 * regions!  The simplest solution is to ATTACH -> SINGLESTEP -> CONT on
	 * every thread.
	 */
	apply_to_all_threads(move_out_of_regions, NULL,
			     NULL, NULL, NULL);

	/* Replacy bodies of instructions. */
	buf_for_each(it, patches_list) {

		void *origin;
		u8   *head;

		patch = *it;

		origin = cast(void*, patch_origin(patch));
		head   = cast(u8*, patch_head(patch));

		for (size_t i=0; i<patch->region_insns_cnt; ++i) {

			ptrdiff_t diff;

			diff = (cast(void*, patch_insn_addr(patch, i)) -
				origin);

			assert(diff >= 0);
			for (size_t bi=1; bi<patch_insn_size(patch, i); ++bi) {
				head[diff + bi] = patch->region[diff + bi];
			}
		}
	}

	sync_cores();

	/* Set head of each instructions except the first one. */
	buf_for_each(it, patches_list) {

		void *origin;
		u8   *head;

		patch = *it;

		origin = cast(void*, patch_origin(patch));
		head   = cast(u8*, patch_head(patch));

		for (size_t i=1; i<patch->region_insns_cnt; ++i) {

			ptrdiff_t diff;

			diff = (cast(void*, patch_insn_addr(patch, i)) -
				origin);

			assert(diff >= 0);
			head[diff] = patch->region[diff];
		}
	}

	sync_cores();

	/*
	 * Set jump at the head of the first instruction.
	 *
	 * We also don't need the disassembled instruction anymore, but we do
	 * need the original bytes.
	 */
	buf_for_each(it, patches_list) {
		patch = *it;
		cast(u8*, patch_head(patch))[0] = patch->region[0];
		compute_restored_region(patch);
		patch->tp.dfunc = NULL;
	}

	sync_cores();
out:
	buf_del(patches_list);
}

void unpatch_begin_arch(void)
{
	sync_cores();
	buf_new(patches_list);
}

void unpatch_arch(struct patch_struct *patch)
{
	buf_push(patches_list, &patch);
	lock_first_head(patch);
}

void unpatch_end_arch(void)
{
	struct patch_struct **it, *patch;

	if (0 == buf_cnt(patches_list)) {
		goto out;
	}

	/* There's no jump possible at this point. */
	sync_cores();

	/*
	 * Since there's a dependency between the first instruction and the
	 * rest, we have to lock in two steps for unpatching.
	 */
	buf_for_each(it, patches_list){
		lock_other_heads(*it);
	}
	sync_cores();

	/* Then we can safely restore the bodies. */
	buf_for_each(it, patches_list) {

		void *origin;
		u8   *head;

		patch = *it;

		origin = cast(void*, patch_origin(patch));
		head   = cast(u8*, patch_head(patch));

		for (size_t i=0; i<patch->region_insns_cnt; ++i) {

			ptrdiff_t diff;

			diff = (cast(void*, patch_insn_addr(patch, i)) -
				origin);

			assert(diff >= 0);
			for (size_t bi=1; bi<patch_insn_size(patch, i); ++bi) {
				head[diff + bi] = patch->region[diff + bi];
			}
		}
	}

	sync_cores();

	/* And then we can restore the secondary instruction's head. */
	buf_for_each(it, patches_list) {

		void *origin;
		u8   *head;

		patch = *it;

		origin = cast(void*, patch_origin(patch));
		head   = cast(u8*, patch_head(patch));

		for (size_t i=1; i<patch->region_insns_cnt; ++i) {

			ptrdiff_t diff;

			diff = (cast(void*, patch_insn_addr(patch, i)) -
				origin);

			assert(diff >= 0);
			head[diff] = patch->region[diff];
		}
	}

	sync_cores();

	/* Finally the first byte is restored. */
	buf_for_each(it, patches_list) {
		patch = *it;
		cast(u8*, patch_head(patch))[0] = patch->region[0];
	}

	sync_cores();
out:
	buf_del(patches_list);
}

static size_t patch_trampoline_alignment(const struct patch_struct *patch)
{
	return (is_patch_fentry(patch) ?
		cache_l1_size - (sizeof(struct trampoline_info) + sizeof(trampoline_fentry_text)) :
		cache_l1_size - (sizeof(struct trampoline_info) + sizeof(trampoline_generic_text)));
}

static u8 *patch_trampoline_text(const struct patch_struct *patch)
{
	return (is_patch_fentry(patch) ?
		trampoline_fentry_text :
		trampoline_generic_text);

}

static size_t patch_trampoline_text_size(const struct patch_struct *patch)
{
	return (is_patch_fentry(patch) ?
		sizeof(trampoline_fentry_text) :
		sizeof(trampoline_generic_text));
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

	ret = acquire_trampoline(patch_trampoline_alignment(patch),
				 base,
				 pattern,
				 &patch->wr_trampoline,
				 &patch->trampoline);

	if (ret != PATCH_OK) {
		patch->trampoline    = 0;
		patch->wr_trampoline = 0;
		tracef("Can't acquire trampoline");
	}

	return ret;
}

static void fill_trampoline(struct patch_struct *patch)
{
	ptrdiff_t off;
	s32 jmp_offset;
	s32 lea_offset;
	uint handler_tag;
	u8 *text;
	size_t text_size;
	size_t padding_size;

	struct trampoline_info *info;

	text         = patch_trampoline_text(patch);
	text_size    = patch_trampoline_text_size(patch);
	padding_size = (patch_trampoline_alignment(patch) -
			(patch->trampoline % cache_l1_size));

	assert((patch->trampoline % cache_l1_size) +
	       text_size + padding_size + sizeof(struct trampoline_info) ==
	       cache_l1_size);

	if (is_patch_fentry(patch)) {
		handler_tag = HANDLER_FENTRY;
	} else {
		handler_tag = HANDLER_GENERIC;
	}

	offset_to_trampoline_handler(cast(void*, patch->trampoline + text_size),
				     handler_tag, &off);

	if (unlikely(off < MAX_NEG_JMP_REL || off > MAX_POS_JMP_REL)) {
		panic("Handler is too far away from trampoline");
	}

	jmp_offset = off;

	/* Text */
	memcpy(cast(void*, patch->wr_trampoline), text, text_size);

	/* Descriptor offset */
	lea_offset = ABS_CALL_SIZE + padding_size;
	memcpy(cast(void*,
		    patch->wr_trampoline +
		    text_size -
		    ABS_CALL_SIZE -
		    sizeof(lea_offset)),
	       &lea_offset,
	       sizeof(lea_offset));

	/* call displacement */
	memcpy(cast(void*, patch->wr_trampoline + text_size - sizeof(jmp_offset)),
	       &jmp_offset, sizeof(jmp_offset));

	/* Padding */
	memset(cast(void*, patch->wr_trampoline + text_size), 0xcc, padding_size);

	/* Descriptor */
	info = cast(void*, patch->wr_trampoline + text_size + padding_size);

	info->probe     = patch->tp.probe;
	info->user_data = patch->tp.user_data;
	info->olx_addr  = patch->olx.begin;
	info->real_pc   = patch_origin(patch);
	info->k         = patch_end(patch) - patch_origin(patch);

	if (patch->tp.flags & PATCH_POST_PROBE) {
		info->has_post_probe = 1;
	}
}

static void make_patch_olx(struct patch_struct *patch)
{
	uptr olx_k;

	if (patch->tp.flags & PATCH_POST_PROBE) {
		if (is_patch_fentry(patch)) {
			olx_k = patch_end(patch);
		} else {
			olx_k = cast(uptr, &generic_post_handler);
		}
	} else {
		olx_k = patch_end(patch);
	}

	make_olx(patch_insns(patch),
		 patch->region_insns_cnt,
		 olx_k,
		 patch->olx_offsets,
		 &patch->olx);
}

static bool is_insn_bb_entry(const struct patch_struct *patch, size_t i)
{
	uptr *bb_entry;
	uptr addr;

	addr = patch_insn_addr(patch, i);

	assert(patch->tp.dfunc);

	buf_for_each(bb_entry, patch->tp.dfunc->arch.bb_entries) {
		if (*bb_entry == addr) {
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

	total_size = patch_insn_size(patch, 0) - nop_pad;

	for (i=1; i<max_i && total_size < CALL_INSN_SIZE; ++i) {
		cs_insn *insn = patch_insn(patch, i);
		if (!is_insn_patchable(insn)) {
			break;
		}
		total_size += insn->size;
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

static u8 fix_bytes[] = {
	0xcc,
	0x06,
	0x07,
	0x0e,
	0x16,
	0x17,
	0x1e,
	0x1f,
	0x27,
	0x2f,
	0x37,
	0x3f,
	0x60,
	0x61,
	0x62,
	0x82,
	0x9a,
	0xc4,
	0xc5,
	0xce,
	0xd4,
	0xd5,
	0xea,
};

static patch_err do_try_nop_jmp_fit(struct patch_struct *patch)
{
	struct jmp_pattern pattern;
	uptr nop_begin;
	size_t nop_size;
	patch_err err;
	struct wxe_addr wxe_hole;
	s32 jmp_off;
	size_t hole_size;

	hole_size = CALL_INSN_SIZE - patch_size(patch);

	err = dwarf_acquire_hole(patch_origin(patch) + 1,
				 hole_size,
				 &nop_begin, &nop_size);

	if (PATCH_OK != err) {
		err = PATCH_EFAIL;
		goto out;
	}

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	err = try_acquire_trampoline(patch, &pattern, 0);

	if (PATCH_OK != err) {
		dwarf_release_hole(nop_begin, nop_size);
		goto out;
	}

	patch->arch.algo      = ARCH_ALGO_NOP_JMP_FIT;
	patch->arch.nop_pad   = 0;
	patch->arch.nop_off   = 0;
	patch->arch.nop_begin = nop_begin;
	patch->arch.nop_size  = nop_size;

	wxe_hole.ex = cast(void*, nop_begin);

	/* FIXME: Remove panic */
	if (!wxe_fill_writable(&wxe_hole)) {
		panic("W^X error");
	}

	jmp_off = patch->trampoline - patch_origin(patch) - CALL_INSN_SIZE;

	/* Skip bytes from instruction */
	jmp_off >>= (CALL_INSN_SIZE - 1) - hole_size;

	memcpy(cast(void*, wxe_hole.wr), cast(void*, &jmp_off), hole_size);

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
	if (patch_insn_size(patch, 0) >= 2) {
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
		off    = cast(s8, patch_insn(patch, 1)->bytes[0]);
		target = base + off;
		err    = dwarf_acquire_hole(target, CALL_INSN_SIZE, &nop_begin, &nop_size);

		if (PATCH_OK == err){
			goto found_hole;
		}

		/* Punning */
		for (size_t i=0; i<array_size(fix_bytes); ++i) {
			off    = cast(s8, fix_bytes[i]);
			target = base + off;
			err    = dwarf_acquire_hole(target, CALL_INSN_SIZE,
						    &nop_begin, &nop_size);
			if (PATCH_OK == err) {
				goto found_hole;
			}
		}
	}  else {
		goto fit;
	}

	err = PATCH_EFAIL;

	goto out;
fit:
	for (off=-128; off<128; ++off) {
		target = base + off;
		err    = dwarf_acquire_hole(target, CALL_INSN_SIZE,
					    &nop_begin, &nop_size);
		if (PATCH_OK == err) {
			goto found_hole;
		}
	}

	err = PATCH_EFAIL;

	goto out;

found_hole:

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	err = acquire_trampoline(patch_trampoline_alignment(patch),
				 cast(void*, target + CALL_INSN_SIZE),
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
	       trap_byte, target - nop_begin);

	store_jmp(cast(uptr, tgt_addr.wr));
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
	assert(patch_insn_size(patch, 0) >= padding + 1U);
	for (size_t j=0; j<patch_insn_size(patch, 0) - padding - 1U; ++j) {
		assert(k < ARCH_JMP_PATTERN_BYTE_CNT);
		pattern.bytes[k++].type = PATTERN_ANY;
	}

	for (size_t i=1; i<patch->region_insns_cnt; ++i) {

		cs_insn *insn = patch_insn(patch, i);

		for (size_t j=0; j<insn->size; ++j) {

			assert(k < ARCH_JMP_PATTERN_BYTE_CNT);

			pattern.bytes[k].type      = PATTERN_FIX;
			pattern.bytes[k].bytes_cnt = 1;
			pattern.bytes[k].any_of[0] = insn->bytes[j];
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
	for (size_t j=0; j<patch_insn_size(patch, 0) - padding - 1U; ++j) {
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

		pattern.bytes[k].type = PATTERN_FIX;

		static_assert(sizeof(pattern.bytes[k].any_of) >=
			      sizeof(fix_bytes),
			      "Overflow");

		memcpy(pattern.bytes[k].any_of,
		       fix_bytes,
		       sizeof(fix_bytes));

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

	for (size_t padding=0; padding<patch_insn_size(patch, 0); ++padding) {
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

	for (size_t padding=0; padding<patch_insn_size(patch, 0); ++padding) {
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
	default: { }
	}

	switch ((ret = try_nop_jmp_fit(patch))) {
	case PATCH_OK:
		goto out;
	case PATCH_ETRAMP:
		goto fail;
	default: { }
	}

	switch ((ret = try_nop_jmp(patch))) {
	case PATCH_OK:
		goto out;
	default: { }
	}

	switch (((ret = try_alias(patch)))) {
	case PATCH_OK:
		goto out;
	default: { }
	}

	/*
	 * NOTE!  This is reseting the patch window.  Do not move this around!
	 */
	switch ((ret = try_punning(patch))) {
	case PATCH_OK:
		goto out;
	default: { }
	}

fail:
	tracef("do_make_patch_arch [%s %s]",
	       patch_insn(patch, 0)->mnemonic,
	       patch_insn(patch, 0)->op_str);
out:
	return ret;
}

static patch_err check_head(const struct patch_struct *patch)
{
	return (is_insn_patchable(patch_insn(patch, 0)) ?
		PATCH_OK :
		PATCH_EFAIL);
}

static size_t list_instruction_sizes_around(const struct patch_struct *patch,
					    u8 sizes[MAX_REGION_INSN])
{
	size_t sizes_cnt;
	size_t total_size;
	const cs_insn *insns;
	size_t insns_cnt;
	u8 endbr64[] = {
		0xf3, 0x0f, 0x1e, 0xfa,
	};

	insns     = patch->tp.dfunc->insns;
	insns_cnt = patch->tp.dfunc->insns_cnt;

	sizes_cnt  = 0;
	total_size = 0;

	for (size_t k=patch->tp.func_off; k<insns_cnt; ++k) {

		size_t size;

		size = insns[k].size;

		if (size == sizeof(endbr64) &&
		    0 == memcmp(endbr64, (void*)insns[k].address, size)) {
			break;
		}

		sizes[sizes_cnt++] = size;

		total_size += size;

		if (total_size >= JMP_INSN_SIZE) {
			break;
		}
	}

	return sizes_cnt;
}

static const char *fmt_algo(enum patch_arch_algo algo)
{
       switch (algo) {
       case ARCH_ALGO_NONE:        return "none";
       case ARCH_ALGO_FIT:         return "fit";
       case ARCH_ALGO_PUNNING:     return "punning";
       case ARCH_ALGO_ALIAS:       return "alias";
       case ARCH_ALGO_NOP_JMP_FIT: return "nop-fit";
       case ARCH_ALGO_NOP_JMP:     return "nop";
       }

       panic("Invalid algorithm: %d", algo);
}

patch_err make_patch_arch(struct patch_struct *patch)
{
	patch_err ret;

	ret = PATCH_EFAIL;

	patch->arch.algo = ARCH_ALGO_NONE;

	if (PATCH_OK != check_head(patch)) {
		tracef("Illegal instruction in patch: [%s %s]",
		       patch_insn(patch, 0)->mnemonic,
		       patch_insn(patch, 0)->op_str);
		goto out;
	}

	compute_patch_window(patch, 0);

	ret = do_make_patch_arch(patch);

	if (PATCH_OK == ret) {
		compute_patched_region(patch);
		make_patch_olx(patch);
		fill_trampoline(patch);
	}

	if (tracepoint_enabled(libpatch, x86_64_patch)) {

		u8 sizes[MAX_REGION_INSN] __unused;
		size_t sizes_cnt __unused;

		sizes_cnt = list_instruction_sizes_around(patch,
							  sizes);
		tracepoint(libpatch, x86_64_patch,
			   patch_origin(patch),
			   sizes,
			   sizes_cnt,
			   fmt_algo(patch->arch.algo));
	}
out:
	return ret;
}

struct pflow *drop_patch_arch(struct patch_struct *patch)
{
	struct pflow *pflow;

	pflow = make_pflow();

	switch (patch->arch.algo) {
	case ARCH_ALGO_NOP_JMP:
	case ARCH_ALGO_NOP_JMP_FIT:
		chain_pflow(pflow,
			    patch->arch.nop_begin,
			    patch->arch.nop_size);
	default: { }
	}

	if (patch->trampoline) {
		chain_pflow(pflow, patch->trampoline, cache_l1_size);
	}

	if (patch->olx.size > 0) {
		chain_pflow(pflow,
			    patch->olx.begin,
			    patch->olx.size);
	}

	return pflow;
}
