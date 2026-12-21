/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022-23 Olivier Dion <odion@efficios.com>
 */

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/reg.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#include <olx/olx.h>

#include "arch/dwarf.h"
#include "arch/dynamic.h"
#include "arch/internal.h"
#include "arch/probe.h"
#include "core/attr.h"
#include "core/const.h"
#include "core/gc.h"
#include "core/last-error.h"
#include "core/olx.h"
#include "core/patch.h"
#include "core/thread.h"
#include "core/trampoline.h"
#include "core/wxe.h"
#include "common/membarrier.h"

#define INT3     0xcc
#define JMP8     0xeb
#define CALL32   0xe8
#define JMP32    0xe9
#define NOP      0x90

/* jmp DISP(%rip) */
#define JMP_ABS_SIZE 6u

struct landing_pad {
	u8 endbr64[4];
	union {
		u8 jmp32[5];
		struct {
			u8  jmp_opcode;
			s32 jmp_disp;
		} cattr_packed;
	};
} cattr_packed;

struct call_landing_pad {
	u8 endbr64[4];
	struct {
		union {
			u8 bytes[5];
			struct {
				u8  opcode;
				s32 disp;
			} cattr_packed;
		} call;
		union {
			u8 jmp32[5];
			struct {
				u8  opcode;
				s32 disp;
			} cattr_packed;
		} jmp;
	} cattr_packed;
} cattr_packed;

static_assert(sizeof(struct landing_pad) == 9,
	      "wrong sizeof landing pad");

static const struct jmp_pattern any_jmp_pattern = {
	.bytes = {
		{
			.type = PATTERN_ANY,
		},
		{
			.type = PATTERN_ANY,
		},
		{
			.type = PATTERN_ANY,
		},
		{
			.type = PATTERN_ANY,
		},
	},
};

static void drop_patch_arch_immediate(struct patch_struct *patch);

static inline void sync_cores(void)
{
	if (unlikely(membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED_SYNC_CORE, 0, 0) < 0)) {
		panic("sync_cores() - %m");
	}
}

static inline void store_byte(uptr at, u8 byte)
{
	memcpy(cast(void*, at), &byte, sizeof(u8));
}

static void store_jmp(uptr at)
{
	/* 0xe9 is the opcode for a 5 bytes jump. */
	store_byte(at, 0xe9);
}

#ifndef ARCH_SHSTK_STATUS
#  define ARCH_SHSTK_STATUS 0x5005
#endif

#ifndef ARCH_SHSTK_SHSTK
#  define ARCH_SHSTK_SHSTK (1UL << 0)
#endif

/*
 * Relocated calls -- call instructions moved out of line into the OLX buffer
 * because they share a patch region -- are emulated as `push <original return
 * address>; jmp <target>', so that the callee sees the return address it has in
 * the original program.  Stack unwinders (C++ exceptions, backtrace(3),
 * pthread_cancel forced unwinding), debuggers and profilers look that address
 * up in the program's unwind tables.  A return address inside a trampoline or
 * an OLX buffer has no unwind information: unwinding stops there, and a C++
 * throw through such a frame ends in std::terminate.
 *
 * Control flow is unchanged: a relocated call used to return to the trampoline
 * or the OLX buffer, which jumped back to that same original address.
 *
 * The emulation unbalances a CET shadow stack (the callee's `ret' would not
 * match it), so when the process runs with shadow stacks enabled, relocated
 * calls keep executing a real `call' from the trampoline or the OLX buffer.
 */
static bool relocated_calls_return_to_origin(void)
{
	static int cached = -1;
	int value = __atomic_load_n(&cached, __ATOMIC_RELAXED);

	if (value < 0) {
		unsigned long features = 0;

		value = !(0 == syscall(SYS_arch_prctl, ARCH_SHSTK_STATUS, &features) &&
			  (features & ARCH_SHSTK_SHSTK));
		__atomic_store_n(&cached, value, __ATOMIC_RELAXED);
	}

	return value;
}

/*
 * Check if INSN is patchable.
 *
 * The list of unpatchable instructions are hard coded, but it would be possible
 * in the future to let user specify pattern of bytes to blacklist.
 *
 * To add an instruction that is not patchable, add a FORBID definition.
 */
static bool is_insn_patchable(const struct insn *insn)
{

#define FORBID(NAME, BYTES...)					\
	u8 NAME[] = { BYTES };					\
								\
	if (insn->size == sizeof(NAME) &&			\
	    (0 == memcmp(insn->bytes, NAME, sizeof(NAME)))) {	\
		return false;					\
	}							\

	/*
	 * endbr64 is part of the Intel Control-flow Enforcement Technology
	 * (CET).  Patching this instruction would result in a fault if the
	 * processor was in the Wait For Endbranch (WFE) state.
	 *
	 * See <https://doi.org/10.1145/3337167.3337175>.
	 */
	FORBID(endbr64, 0xf3, 0x0f, 0x1e, 0xfa);

#undef FORBID

	return true;
}

/*
 * Determine the bytes to copy when uninstalling the patch.  In other words, the
 * original bytes prior to patching.
 */
static void compute_restored_region(struct patch_struct *patch)
{
	u8 *region;

	region = patch->arch.region;

	for (size_t k=0; k<patch->region_insns_cnt; ++k) {

		struct insn *insn = patch_insn(patch, k);

		memcpy(region, insn->bytes, insn->size);

		region += insn->size;
	}

	assert(ARCH_MAX_REGION_SIZE >= region - patch->arch.region);
}

/*
 * Determine the byte to copy when installing the patch.
 *
 * ARC_ALGO_NOP_JMP: The first byte is the opcode for a relative short jump with
 * a 8 bits displacement.  Thus the final region is [0xeb displacement].
 *
 * ARCH_ALGO_NOP_JMP_FIT: The first byte is the opcode for a relative long jump
 * with a 32 bits displacement.  The displacement is actually encoded in the
 * padding after the function and before the next function and does not need to
 * be done in the patching protocol.  Thus the final region is [0xe9].
 *
 * ARCH_ALGO_ALIAS: The first byte is the opcode for a relative long jump with a
 * 32 bits displacement.  The displacement is actually encoded in the next
 * instructions.  Currently, the next instructions are overwritten even though
 * they do not change.  This could be optimized, but the alias algorithm is not
 * often used anyway.
 *
 * ARCH_ALGO_FIT and ARG_ALGO_PUNNING: The first byte is the opcode for a
 * relative long jump with a 32 bits displacement.  The displacement is fully
 * determined by Libpatch and is the distance between the patch trampoline and
 * its origin.
 *
 * NOTE: Unused bytes after the region are set to int3.  Stricly speaking this
 * is not necessary because these bytes are guaranteed to be never executed.
 * The function original bytes are also cached as long as a patch exist in a
 * function, so it is still possible to disassemble the function.  However, by
 * doing so, it helps a lot when debugging.
 */
static void compute_patched_region(struct patch_struct *patch)
{
	size_t k;
	size_t rest;
	s32 jmp_off;
	u8 *region;

	assert(patch_size(patch) < ARCH_MAX_REGION_SIZE);

	region = patch->arch.region;

	jmp_off = (cast(void*, patch->trampoline.ex) -
		   cast(void*, patch_origin(patch) +
			patch->arch.nop_pad +
			CALL_INSN_SIZE));

	/* Copy the instructions first. */
	k = 0;
	for (size_t i=0; i<patch->region_insns_cnt; ++i) {
		const struct insn *insn = patch_insn(patch, i);
		for (size_t bi=0; bi<insn->size; ++bi) {
			region[k++] = insn->bytes[bi];
		}
	}
	assert(k == patch_size(patch));

	/*
	 * Fill in any NOP padding if any.
	 */
	for (k=0; k<patch->arch.nop_pad; ++k) {
		region[k] = NOP;
	}

	switch (patch->arch.algo) {
	case ARCH_ALGO_NONE:
		panic("wrong logic");
	case ARCH_ALGO_NOP_JMP_ALIAS:
		region[k++] = JMP8;
		region[k++] = patch->arch.nop_off;
		k = patch_size(patch);
		assert(0 == patch->arch.nop_pad);
		break;
	case ARCH_ALGO_NOP_JMP_PUNNING:
		region[k++] = JMP8;
		region[k++] = patch->arch.nop_off;
		assert(0 == patch->arch.nop_pad);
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
	case ARCH_ALGO_FIT: 	/* fall through */
	case ARCH_ALGO_PUNNING:
		region[k++] = JMP32;
		memcpy(&region[k], &jmp_off, sizeof(jmp_off));
		k += sizeof(jmp_off);
		break;
	case ARCH_ALGO_TRAP:
		assert(k == 0);
		memset(&region[k], INT3, patch_size(patch));
		k = patch_size(patch);
		break;
	}

	assert(k <= patch_size(patch));
	rest = patch_size(patch) - k;

	if (rest) {
		memset(&region[k], INT3, rest);
		k += rest;
	}

	assert(k == patch_size(patch));
}

/*
 * Lock head of instructions in the region of PATCH starting at START and ending
 * at UP_TO.
 *
 * An instruction is locked into place by setting a trap (int3) at its first
 * byte.
 *
 * It is safe to do so in any order, see the AMD64 Architecture Programmer’s
 * Manual Volume 2: System Programming section Asynchronous modification
 * <https://www.amd.com/system/files/TechDocs/24593.pdf>.
 */
static void lock_heads(struct patch_struct *patch, size_t start, size_t up_to)
{
	void *origin;
	u8 *head;

	assert(start <= up_to);

	origin = cast(void*, patch_origin(patch));
	head   = cast(u8*, patch_head(patch));

	for (size_t i=start; i<up_to; ++i) {

		ptrdiff_t diff;

		diff = cast(void*, patch_insn_addr(patch, i)) - origin;

		assert(diff >= 0);
		head[cast(u64, diff)] = INT3;
	}
}

/*
 * Lock every instruction in the PATCH region at the exception of the
 * instrumented instruction.
 */
static void lock_other_heads(struct patch_struct *patch)
{
	lock_heads(patch, 1, patch->region_insns_cnt);
}

/*
 * Lock only the instrumented instruction in the PATCH region.
 */
static void lock_first_head(struct patch_struct *patch)
{
	lock_heads(patch, 0, 1);
}

/*
 * Move thread with TID out of any patch regions to the corresponding OLX buffer
 * instruction.
 *
 * This step is only necessary because of the punning algorithm.  See the
 * Libpatch paper about details.
 *
 * NOTE: If it weren't of signal, all of this could be replaced by
 * single-stepping once all the threads in the program.
 */
#if 0
__unused
static int move_out_of_regions(void *nil, pid_t tid)
{
	(void)nil;
	(void)tid;

	unw_cursor_t cur, cur_cp;
	unw_addr_space_t as;
	void *handle;
	uptr rip;

	struct patch_struct *patch;

	as     = unw_create_addr_space(&_UPT_accessors, 0);
	handle = _UPT_create(tid);

	/*
	 * FIXME: Why is the caching policy set to none here?  I can't remember
	 * why.  It is probably safe to remove that.
	 */
	unw_set_caching_policy(as, UNW_CACHE_NONE);

	unw_init_remote(&cur, as, handle);

	/*
	 * The target thread is guaranteed to have been stopped by SIGSTOP.  But
	 * it can still be in a signal handler.  If that's the case, then the
	 * return address on the stack must be check to ensure it does not
	 * return to a region.
	 *
	 * It's also possible that the thread call a function and will return in
	 * a region.  This is okay, because the instruction after a call is
	 * marked as a basic block entry and will trigger a trap/illegal signal.
	 *
	 * So really, we need to check if the thread is in a signal handler and
	 * if it will returns to a region or if the current program counter is
	 * in a region.
	 *
	 * This check is somewhat not optimized here because it is made on all
	 * patches.  However, this only formally need to be done on patches that
	 * have been installed.
	 */
	cur_cp = cur;

	do {
		unw_word_t ip;

		unw_get_reg(&cur_cp, UNW_REG_IP, &ip);

		/*
		 * We can skip if the thread is in Libpatch trap handler!
		 *
		 * The only danger is if the user signal handler reads REG_RIP
		 * and for some reason changes its content base on the old
		 * value.  Like Libpatch does in `on_trap()'.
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
	patch = find_patch(rip);

	/*
	 * No patch!  Fine to go!
	 */
	if (!patch) {
		goto okay;
	}

	/*
	 * Either the thread is exactly at the patch origin or in the next
	 * instructions.
	 *
	 * In the first case, the instrumentation must be done and so the
	 * instruction pointer is set to the trampoline.
	 *
	 * In the second case, the instruction pointer is set to the
	 * corresponding address in the OLX buffer.
	 */
	if (patch_origin(patch) == rip) {
		rip = patch->trampoline.ex;
	} else {
		ssize_t olx_offset;

		olx_offset = -1;
		for (size_t i=1; i<patch->region_insns_cnt; ++i) {
			if (patch_insn(patch, i)->address == rip) {
				/* Enter at the instruction's OLX entry (pre-handler
				 * when it carries an overlap child); see
				 * libpatch_on_trap. */
				olx_offset = patch->arch.entry_offsets[i];
				break;
			}
		}

		assert(olx_offset >= 0);
		assert(patch->olx_addr);
		rip = patch->olx_addr + olx_offset;
	}

	unw_set_reg(&cur, UNW_REG_IP, rip);
okay:
	_UPT_destroy(handle);
	unw_destroy_addr_space(as);

	return 0;
}
#endif

/*
 * See the Libpatch paper about details.
 */
void install_patches_arch(struct cds_list_head *patches)
{
	struct patch_struct *patch;

	/* Pre-compute regions. */
	cds_list_for_each_entry(patch, patches, pending_node) {
		compute_patched_region(patch);
	}

	sync_cores();

	/*
	 * 1) Lock patches.
	 */
	cds_list_for_each_entry(patch, patches, pending_node) {
		lock_first_head(patch);
		lock_other_heads(patch);
	}

	sync_cores();

	/*
	 * 2) Threads eviction.
	 *
	 * This step is not necessary for now because Libpatch assumes that all
	 * instructions in the program are possible basic block entry.
	 *
	 * This step will be necessary if this assumption is not hold anymore.
	 */
#if 0
	apply_to_all_threads(move_out_of_regions, NULL,
			     NULL, NULL, NULL);
#endif

	/*
	 * 3) Bodies patching.
	 */
	cds_list_for_each_entry(patch, patches, pending_node) {

		void *origin;
		u8   *head;

		origin = cast(void*, patch_origin(patch));
		head   = cast(u8*, patch_head(patch));

		for (size_t i=0; i<patch->region_insns_cnt; ++i) {

			ptrdiff_t diff;

			diff = (cast(void*, patch_insn_addr(patch, i)) -
				origin);

			assert(diff >= 0);
			for (size_t bi=1; bi<patch_insn_size(patch, i); ++bi) {
				head[diff + bi] = patch->arch.region[diff + bi];
			}
		}
	}

	sync_cores();

	/*
	 * Head unpatching.
	 */
	cds_list_for_each_entry(patch, patches, pending_node) {

		void *origin;
		u8   *head;

		origin = cast(void*, patch_origin(patch));
		head   = cast(u8*, patch_head(patch));

		for (size_t i=1; i<patch->region_insns_cnt; ++i) {

			ptrdiff_t diff;

			diff = (cast(void*, patch_insn_addr(patch, i)) -
				origin);

			assert(diff >= 0);
			head[diff] = patch->arch.region[diff];
		}
	}

	sync_cores();

	/*
	 * Unlock patches
	 */
	cds_list_for_each_entry(patch, patches, pending_node) {
		cast(u8*, patch_head(patch))[0] = patch->arch.region[0];
	}

	sync_cores();
}

/*
 * See the Libpatch paper about details.
 */
void uninstall_patches_arch(struct cds_list_head *patches)
{
	struct patch_struct *patch;

	/* Pre-compute regions. */
	cds_list_for_each_entry(patch, patches, pending_node) {
		compute_restored_region(patch);
	}

	sync_cores();

	/*
	 * 1.1) Lock patches.
	 */
	cds_list_for_each_entry(patch, patches, pending_node) {
		lock_first_head(patch);
	}

	sync_cores();

	/*
	 * 1.2)
	 */
	cds_list_for_each_entry(patch, patches, pending_node) {
		lock_other_heads(patch);
	}

	sync_cores();

	/*
	 * 2) Bodies unpatching.
	 */
	cds_list_for_each_entry(patch, patches, pending_node) {

		void *origin;
		u8   *head;

		origin = cast(void*, patch_origin(patch));
		head   = cast(u8*, patch_head(patch));

		for (size_t i=0; i<patch->region_insns_cnt; ++i) {

			ptrdiff_t diff;

			diff = (cast(void*, patch_insn_addr(patch, i)) -
				origin);

			assert(diff >= 0);
			for (size_t bi=1; bi<patch_insn_size(patch, i); ++bi) {
				head[diff + bi] = patch->arch.region[diff + bi];
			}
		}
	}

	sync_cores();

	/*
	 * 3) Unlock patches.
	 */
	cds_list_for_each_entry(patch, patches, pending_node) {

		void *origin;
		u8   *head;

		origin = cast(void*, patch_origin(patch));
		head   = cast(u8*, patch_head(patch));

		for (size_t i=0; i<patch->region_insns_cnt; ++i) {

			ptrdiff_t diff;

			diff = (cast(void*, patch_insn_addr(patch, i)) -
				origin);

			assert(diff >= 0);
			head[diff] = patch->arch.region[diff];
		}
	}

	sync_cores();
}

static bool append_landing_pad_size_for_insn(const struct patch_struct *patch,
					     size_t k,
					     size_t *landing_pad_sizes,
					     size_t *landing_pads_cnt)
{
	cs_insn *insn;
	cs_detail *detail;
	bool is_call = false;
	bool is_relative = false;

	insn = disasm_one_insn(patch_insn_bytes(patch, k),
			       patch_insn_size(patch, k),
			       patch_insn_addr(patch, k));
	if (!insn) {
		return false;
	}

	detail = insn->detail;
	assert(detail);

	for (size_t gi=0; gi<detail->groups_count; ++gi) {
		switch (detail->groups[gi]) {
		case CS_GRP_CALL:
			is_call = true;
			break;
		case CS_GRP_BRANCH_RELATIVE:
			is_relative = true;
			break;
		default:
			break;
		}
	}

	if (is_relative) {
		assert(*landing_pads_cnt < ARCH_MAX_REGION_INSN + 1);
		/* See push_landing_pad(). */
		landing_pad_sizes[(*landing_pads_cnt)++] =
			(is_call && !relocated_calls_return_to_origin()) ?
				sizeof(struct call_landing_pad) :
				sizeof(struct landing_pad);
	}

	disasm_drop_one_insn(insn);
	return true;
}

static bool patch_landing_pad_sizes(const struct patch_struct *patch,
				    size_t *landing_pad_sizes,
				    size_t *landing_pads_cnt)
{
	*landing_pads_cnt = 0;

	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		if (!append_landing_pad_size_for_insn(patch, k,
						      landing_pad_sizes,
						      landing_pads_cnt)) {
			return false;
		}
	}

	switch (patch_insn_bytes(patch, patch->region_insns_cnt - 1)[0]) {
	case CALL32:
	case JMP32:
		break;
	default:
		assert(*landing_pads_cnt < ARCH_MAX_REGION_INSN + 1);
		landing_pad_sizes[(*landing_pads_cnt)++] =
			sizeof(struct landing_pad);
	}

	return true;
}

static u64 patch_trampoline_size(const size_t *landing_pad_sizes,
				 size_t landing_pads_cnt)
{
	const u64 jmp_olx_size = 6 + 8;
	u64 size = jmp_olx_size;

	for (size_t i=0; i<landing_pads_cnt; ++i) {
		size += landing_pad_sizes[i];
	}

	return size;
}

static u8 patch_probe_descriptor_states_for(const struct dfunc *dfunc,
					    const struct patch_exec_model *exec_model,
					    bool gpr_only)
{
	u8 states = 0;

	if (gpr_only) {
		return PROBE_STATE_GPR_ONLY;
	}

	if ((exec_model->probe.read_registers & PATCH_REGS_X86_64_EXTENDED)) {
		states |= TRAMPOLINE_DO_XSAVE;
	}

	if (exec_model->probe.write_registers & PATCH_REGS_X86_64_EXTENDED) {
		states |= TRAMPOLINE_DO_XSAVE | TRAMPOLINE_DO_XRESTORE;
	}

	if (dfunc->arch.touch_extended_states) {
		if (exec_model->probe.clobber_registers & PATCH_REGS_X86_64_EXTENDED) {
			states |= TRAMPOLINE_DO_XSAVE | TRAMPOLINE_DO_XRESTORE;
		}
	}

	return states;
}

static u8 patch_probe_descriptor_states(const struct patch_struct *patch)
{
	return patch_probe_descriptor_states_for(patch->dfunc, &patch->exec_model,
						 patch->gpr_only);
}

/*
 * PATCH provides a valid trampoline solution for the specified jump pattern.
 * However, the jump to the trampoline from the patch origin does not
 * necessarily have to be at the trampoline's beginning, i.e., at the
 * instruction cache line boundary.  Additionally, the patch owns all bytes in
 * the instruction cache line where the trampoline resides.  Therefore, it is
 * essential to ensure that the following conditions are met:
 *
 *   1. The 8-byte address of the OLX buffer can be encoded with its natural
 *      alignment of 8 bytes.
 *
 *   2. The landing pads can be individually encoded anywhere within the
 *      trampoline.  Relative calls use a larger call landing pad than jumps.
 *
 * This function does not directly find a solution for the above conditions but
 * ensures that at least one solution exists. By verifying these conditions,
 * subsequent code paths can avoid complex checks while incrementally generating
 * a solution.
 *
 * For example, consider the possible trampoline layouts below, assuming an
 * instruction cache line size of 64 bytes. 'J' denotes the jump instruction to
 * the buffer OLX, where the patch origin lands. 'A' represents the encoding of
 * the address to the OLX buffer, which must always start at column 0 due to its
 * natural alignment. 'L's represent the landing pads.
 *
 *   0 1 2 3 4 5 6 7
 * 0 A A A A A A A A
 * 1   J J J J J J L
 * 2 L L L L L L L L
 * 3 L L L L L L L L
 * 4 L L L L L L L L
 * 5 L L L L L L L
 * 6
 * 7
 *
 *   0 1 2 3 4 5 6 7
 * 0 J J J J J J J
 * 1 A A A A A A A A
 * 2 L L L L L L L L
 * 3 L L L L L L L L
 * 4 L L L L L L L L
 * 5 L L L L L L L
 * 6
 * 7
 *
 *   0 1 2 3 4 5 6 7
 * 0 A A A A A A A A
 * 1 L L L L L L L L
 * 2 L L L L L L L L
 * 3 L L L L L L L L
 * 4 L L L L L L L
 * 5
 * 6     J J J J J J
 * 7 J
 */
static bool ensure_trampoline_fit(const struct patch_struct *patch)
{
	size_t trampoline_size_before_entry;
	size_t trampoline_size_after_entry;
	uptr   trampoline_entry;
	uptr   trampoline_head;
	size_t trampoline_size;
	size_t address_padding;
	size_t landing_pad_sizes[ARCH_MAX_REGION_INSN + 1];
	size_t landing_pads_cnt;

	/* Ensure that patch windows was computed. */
	assert((1 <= patch->region_insns_cnt) &&
	       (patch->region_insns_cnt <= ARCH_MAX_REGION_INSN));

	if (!patch_landing_pad_sizes(patch, landing_pad_sizes,
				     &landing_pads_cnt)) {
		return false;
	}

	trampoline_entry = patch->trampoline.ex;

	/*
	 * The trampoline head is always aligned on a instruction cache line.
	 * The head can be determined using the trampoline entry and the
	 * instruction cache line size.
	 */
	trampoline_head = ((trampoline_entry / instruction_cache_line_size) *
			   instruction_cache_line_size);

	/*
	 * The available bytes before the trampoline entry.
	 */
	assert(trampoline_entry >= trampoline_head);
	trampoline_size_before_entry = trampoline_entry - trampoline_head;

	/*
	 * The available bytes after the trampoline entry.
	 */
	assert(instruction_cache_line_size >= trampoline_size_before_entry);
	trampoline_size_after_entry = (instruction_cache_line_size -
				       trampoline_size_before_entry);

	/*
	 * Total size of the trampoline, including landing pads.  This is not
	 * the allocated size, which is always the size of an instruction cache
	 * line, but rather the total size of instructions that must be encoded.
	 */
	trampoline_size = patch_trampoline_size(landing_pad_sizes,
						landing_pads_cnt);

	/*
	 * Can not fit everything within the instruction cache line.
	 */
	if (trampoline_size > instruction_cache_line_size) {
		return false;
	}

	/*
	 * The size after the entry must be able to encode a jmp DISP(%rip).
	 */
	if (trampoline_size_after_entry < JMP_ABS_SIZE) {
		return false;
	}

	trampoline_size_after_entry -= JMP_ABS_SIZE;

	address_padding = pow2_padding(trampoline_entry + JMP_ABS_SIZE, alignof(uptr));

	if (trampoline_size_after_entry >= sizeof(uptr) + address_padding) {
		trampoline_size_after_entry -= sizeof(uptr) + address_padding;
	} else if (trampoline_size_before_entry >= sizeof(uptr)) {
		trampoline_size_before_entry -= sizeof(uptr);
	} else {
		return false;
	}

	for (size_t i=0; i<landing_pads_cnt; ++i) {
		size_t landing_pad_size = landing_pad_sizes[i];
		if (trampoline_size_after_entry >= landing_pad_size) {
			trampoline_size_after_entry -= landing_pad_size;
			continue;
		}
		if (trampoline_size_before_entry >= landing_pad_size) {
			trampoline_size_before_entry -= landing_pad_size;
			continue;
		}
		return false;
	}

	return true;
}

static bool try_acquire_trampoline(void *base,
				   struct patch_struct *patch,
				   const struct jmp_pattern *pattern,
				   size_t origin_offset,
				   struct demand_budget *budget)
{
	bool success;

	if (NULL == base) {
		base = cast(void*, (patch_origin(patch) +
				    origin_offset +
				    JMP_INSN_SIZE));
	}

	patch->trampoline.ex = 0;
	patch->trampoline.wr = 0;

	success = acquire_trampoline(instruction_cache_line_size - JMP_ABS_SIZE,
				     base,
				     pattern,
				     budget,
				     &patch->trampoline.wr,
				     &patch->trampoline.ex);

	if (!success) {
		goto out;
	}

	success = ensure_trampoline_fit(patch);

	if (!success) {
		release_trampoline(cast(void *, patch->trampoline.ex));
		patch->trampoline.ex = 0;
		patch->trampoline.wr = 0;
	}
out:
	return success;
}

#define ensure_olx(fn, ...)				\
	if (OLX_OK != fn(__VA_ARGS__)) panic(#fn)

static uptr generic_handler_address(const struct probe_descriptor *pdesc)
{
	return (pdesc->states & PROBE_STATE_GPR_ONLY) ?
		cast(uptr, &gpr_handler) : cast(uptr, &generic_handler);
}

cattr_notnull
static void add_call_to_generic_handler(olx_stream stream,
					const struct probe_descriptor *pdesc,
					uptr real_pc)
{
	u8 prologue[] = {
		/* lea -128(%rsp), %rsp */
		0x48, 0x8d, 0x64, 0x24, 0x80,
	};

	u8 push[] = {
		/* push DISP */
		0x68, -1, -1, -1, -1,
	};

	/*
	 * No need for notrack because the handler has a endbr64 instruction.
	 */
	u8 call_handler[] = {
		/* call *DISP(%rip) */
		0xff, 0x15, -1, -1, -1, -1,
	};

	uptr continuation;

	ensure_olx(olx_add_instruction, stream,
		   &prologue, sizeof(prologue));
	{

		struct probe_descriptor olx_descriptor = *pdesc;

		olx_descriptor.real_pc = real_pc;
		olx_descriptor.states |= PROBE_STATE_POST;

		ensure_olx(olx_add_instruction_referencing_data, stream,
			   &push, sizeof(push),
			   1, OLX_ENCODE32,
			   &olx_descriptor, sizeof(olx_descriptor),
			   alignof(struct probe_descriptor),
			   NULL,
			   -sizeof(call_handler));

		static_assert_pow2(alignof(struct probe_descriptor));
	}

	continuation = generic_handler_address(pdesc);

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &call_handler, sizeof(call_handler),
		   2, OLX_ENCODE32,
		   &continuation, sizeof(uptr), alignof(uptr),
		   NULL,
		   0);
}

static uptr add_jmp_to_continuation(olx_stream stream,
				    uptr (*new_landing_pad)(uptr, uptr, int, void *),
				    void *state,
				    uptr continuation)
{
	u8 jmp_to_tramp[] = {
		/* jmp *DISP(%rip) */
		0xff, 0x25, -1, -1, -1, -1,
	};

	uptr to_trampoline;

	to_trampoline = new_landing_pad(0, continuation, 0, state);

	ensure_olx(olx_add_instruction_referencing_data,
		   stream,
		   &jmp_to_tramp, sizeof(jmp_to_tramp),
		   2, OLX_ENCODE32,
		   &to_trampoline, sizeof(uptr), alignof(uptr),
		   NULL,
		   0);

	return to_trampoline;
}

/*
 * To rebalance the shadow stack.  We need to call further ahead in the OLX to
 * skip the return portion.  From there, we can restore the stack pointer to its
 * correct value for the program while leaving the shadowstack with an extra
 * value, which was already written on the stack in ret_handler_C.
 */
static void rebalance_shadow_stack(olx_stream stream,
				   const struct probe_descriptor *pdesc,
				   u64 *ret_offset)
{
	struct probe_descriptor olx_descriptor = *pdesc;

	olx_descriptor.states |= PROBE_STATE_POST;

	/* lea -0x80(%rsp), %rsp */
	u8 save_redzone[] = {
		0x48, 0x8d, 0x64, 0x24, 0x80,
	};

	/* call DISP */
	u8 call_disp[] = {
		0xe8, -1, -1, -1, -1,
	};

	/* push DISP */
	u8 push_disp[] = {
		0x68, -1, -1, -1, -1,
	};

	/* call *DISP(%rip) */
	u8 call_mem_abs[] = {
		0xff, 0x15, -1, -1, -1, -1,
	};

	/* ret 0x80 */
	u8 ret_80[] = {
		0xc2, 0x80, 0x00,
	};

	/* lea 136(%rsp), %rsp */
	u8 restore_redzone_and_caller[] = {
		0x48, 0x8d, 0xa4, 0x24, 0x88, 0x00, 0x00, 0x00,
	};

	s32 disp1 = (sizeof(save_redzone)       +
		     sizeof(push_disp)          +
		     sizeof(save_redzone)       +
		     sizeof(push_disp)          +
		     sizeof(call_mem_abs)       +
		     sizeof(ret_80));

	uptr ret_handler_addr = cast(uptr, &ret_handler);

	memcpy(&call_disp[1], &disp1, sizeof(disp1));

	/*
	 * ;; Skip the red-zone can call to `DISP1', which is in the OLX buffer.
	 * lea -128(%rsp), %rsp
	 * call DISP1
	 *
	 * ;; Executed when the instrumented function returns. The return
	 * ;;address is moved in the `ret_handler'.
	 *
	 * ;; Save the red-zone and push a dummy value. This is to fake the
	 * ;; address of the original caller. This is overwrite in
	 * ;; `ret_handler_C'.
	 * lea -128(%rsp), %rsp
	 * push DUMMY
	 *
	 * ;; Encode the second OLX descriptor and call instrumentation before
	 * ;; returning to program.
	 * lea -128(%rsp), %rsp
	 * push DISP2 ;; OLX descriptor 2
	 * call *DISP3(%rip) ;; call to ret_handler
	 * ret $0x80
	 *
	 * disp1:
	 * ;; Restore red-zone and remove the return address of `call DISP1'.
	 * lea 136(%rsp), %rsp
	 *
	 * ;; execute program-relocated instructions
	 * goto program_continuation
	 */

	ensure_olx(olx_add_instruction, stream,
		   &save_redzone, sizeof(save_redzone));

	ensure_olx(olx_add_instruction, stream,
		   &call_disp, sizeof(call_disp));

	ensure_olx(olx_stream_current_instruction_offset, stream,
		   ret_offset);

	ensure_olx(olx_add_instruction, stream,
		   &save_redzone, sizeof(save_redzone));

	ensure_olx(olx_add_instruction, stream,
		   &push_disp, sizeof(push_disp));

	ensure_olx(olx_add_instruction, stream,
		   &save_redzone, sizeof(save_redzone));

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &push_disp, sizeof(push_disp),
		   1, OLX_ENCODE32,
		   &olx_descriptor, sizeof(olx_descriptor),
		   alignof(struct probe_descriptor),
		   NULL,
		   -sizeof(call_mem_abs));

	static_assert_pow2(alignof(struct probe_descriptor));

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &call_mem_abs, sizeof(call_mem_abs),
		   2, OLX_ENCODE32,
		   &ret_handler_addr, sizeof(uptr), alignof(uptr),
		   NULL,
		   0);

	ensure_olx(olx_add_instruction, stream,
		   &ret_80, sizeof(ret_80));

	ensure_olx(olx_add_instruction, stream,
		   &restore_redzone_and_caller,
		   sizeof(restore_redzone_and_caller));
}

static void add_call_to_handler(const struct patch_exec_model *exec_model,
				struct probe_descriptor *pdesc,
				olx_stream stream,
				uptr *ret_address)
{
	/* lea -0x80(%rsp), %rsp */
	u8 save_redzone[] = {
		0x48, 0x8d, 0x64, 0x24, 0x80,
	};

	/* push DISP */
	u8 push_disp[] = {
		0x68, -1, -1, -1, -1,
	};

	/* call *DISP(%rip) */
	u8 call_mem_abs[] = {
		0xff, 0x15, -1, -1, -1, -1,
	};

	uptr handler_address;

	switch (exec_model->type) {
	case PATCH_EXEC_MODEL_PROBE:              /* fall through */
	case PATCH_EXEC_MODEL_PROBE_AROUND:       /* fall throught */
		handler_address = generic_handler_address(pdesc);
		break;
	case PATCH_EXEC_MODEL_PROBE_RETURN:
		handler_address = cast(uptr, &ret_handler);
		break;
	default:
		panic("execution model not implemented");
	}

	ensure_olx(olx_add_instruction, stream,
		   &save_redzone, sizeof(save_redzone));

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &push_disp, sizeof(push_disp),
		   1, OLX_ENCODE32,
		   pdesc, sizeof(struct probe_descriptor),
		   alignof(struct probe_descriptor),
		   ret_address,
		   -sizeof(call_mem_abs));

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &call_mem_abs, sizeof(call_mem_abs),
		   2, OLX_ENCODE32,
		   &handler_address, sizeof(uptr), alignof(uptr),
		   NULL,
		   0);
}

static bool is_insn_branch(const cs_insn *insn, bool *ret)
{
	cs_detail *detail = insn->detail;

	assert(detail);

	if (ret) {
		*ret = false;
	}

	for (size_t gi=0; gi<detail->groups_count; ++gi) {
		switch (detail->groups[gi]) {
		case CS_GRP_RET:
			if (ret) {
				*ret = true;
			}
			/* fall through */
		case CS_GRP_JUMP:
			/* fall through */
		case CS_GRP_CALL:
			/* fall through */
		case CS_GRP_BRANCH_RELATIVE:
			return true;
		default:
			break;
		}
	}

	return false;
}

/*
 * An AROUND patch on an indirect near call does not replay the original
 * instruction after the post probe.  The probe may modify application
 * registers -- e.g. a sanitizer re-poisoning a pointer it unpoisoned in its
 * pre probe -- so re-deriving the branch target from application registers
 * or memory can fault, or diverge from the target already resolved for the
 * probe.  Instead, the OLX calls through the resolved target parked at the
 * top of the red-zone by dynamic_handler_indirect_call.
 *
 * This is restricted to near indirect calls:
 *
 *   - At a call site the red-zone is dead -- the callee frame overlaps it --
 *     so parking the target there is legal.  At an indirect jump the
 *     red-zone may be live, e.g. a leaf function's computed goto.
 *
 *   - RIP-based operands are excluded because the resolving `push r/m' is
 *     copied verbatim into the OLX and thus resolves against the OLX
 *     address, not the original instruction's.
 *
 * INVARIANT: this predicate is consulted at two sites that must agree for the
 * same head instruction -- add_call_to_dynamic_generic_handler() (which routes
 * the post probe to dynamic_handler_indirect_call vs dynamic_handler) and
 * make_patch_olx() (which emits `call *-0x8(%rsp)' vs replaying the original).
 * If the two ever diverge, the red-zone slot is either parked but never
 * consumed, or consumed without being parked (a stale read).  Keep them in
 * lockstep.
 */
static bool branch_via_resolved_target(const cs_insn *insn)
{
	const cs_x86 *x86 = &insn->detail->x86;
	const cs_x86_op *op = &x86->operands[0];

	if (X86_INS_CALL != insn->id) {
		return false;
	}

	if (1 != x86->op_count) {
		return false;
	}

	switch (op->type) {
	case X86_OP_REG:
		return true;
	case X86_OP_MEM:
		return X86_REG_RIP != op->mem.base;
	default:
		return false;
	}
}

/* Emit `push *DISP(%rip)' of RETURN_ADDRESS, stored in the OLX data. */
static void add_push_return_address(olx_stream stream, uptr return_address)
{
	u8 push_rip[] = {
		/* push *DISP(%rip) */
		0xff, 0x35, -1, -1, -1, -1,
	};

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &push_rip, sizeof(push_rip),
		   2, OLX_ENCODE32,
		   &return_address, sizeof(uptr), alignof(uptr),
		   NULL,
		   0);
}

static bool is_stack_pointer(x86_reg reg)
{
	return X86_REG_RSP == reg || X86_REG_ESP == reg || X86_REG_SP == reg;
}

enum relocated_call {
	RELOCATED_NOT_A_CALL,
	RELOCATED_CALL_RELATIVE,	/* call rel32 */
	RELOCATED_CALL_INDIRECT,	/* near call r/m64, emulable as jmp r/m64 */
	RELOCATED_CALL_KEPT,		/* call executed as is (see below) */
};

/*
 * Classify a region instruction for relocated call emulation (see
 * relocated_calls_return_to_origin()).  The call/relative tests mirror the
 * ones libolx uses to route a relative branch through a landing pad.
 *
 * An indirect call through a stack-pointer-relative operand is kept: the push
 * of the return address would shift the operand.  Far calls are kept too.
 */
static enum relocated_call classify_relocated_call(const cs_insn *insn)
{
	const cs_detail *detail = insn->detail;
	const cs_x86 *x86 = &detail->x86;
	const cs_x86_op *op = &x86->operands[0];
	bool is_call = false;
	bool is_relative = false;

	for (size_t gi=0; gi<detail->groups_count; ++gi) {
		switch (detail->groups[gi]) {
		case CS_GRP_CALL:
			is_call = true;
			break;
		case CS_GRP_BRANCH_RELATIVE:
			is_relative = true;
			break;
		default:
			break;
		}
	}

	if (!is_call) {
		return RELOCATED_NOT_A_CALL;
	}

	if (is_relative) {
		return RELOCATED_CALL_RELATIVE;
	}

	/* Near indirect call: ff /2. */
	if (0xff != x86->opcode[0] ||
	    2 != ((x86->modrm >> 3) & 0x7) ||
	    0 == x86->encoding.modrm_offset ||
	    1 != x86->op_count) {
		return RELOCATED_CALL_KEPT;
	}

	switch (op->type) {
	case X86_OP_REG:
		if (is_stack_pointer(op->reg)) {
			return RELOCATED_CALL_KEPT;
		}
		break;
	case X86_OP_MEM:
		if (is_stack_pointer(op->mem.base) ||
		    is_stack_pointer(op->mem.index)) {
			return RELOCATED_CALL_KEPT;
		}
		break;
	default:
		return RELOCATED_CALL_KEPT;
	}

	return RELOCATED_CALL_INDIRECT;
}

/*
 * Relocate one region instruction (BYTES, SIZE, at ADDR) into the OLX.
 *
 * When relocated calls are emulated (see relocated_calls_return_to_origin()),
 * a call first pushes its original return address.  A relative call is then
 * relocated as usual: libolx jumps to its landing pad, which jumps to the
 * callee (push_landing_pad()).  An indirect call is replayed as the indirect
 * jump with the same operand (ModRM reg field /2 -> /4), so its target is
 * still resolved from the application registers and memory; libolx relocates
 * a RIP-relative operand of a jump without clobbering registers.
 */
static void relocate_region_insn(olx_stream stream,
				 const u8 *bytes, size_t size, uptr addr,
				 uptr (*new_landing_pad)(uptr, uptr, int, void *),
				 void *state,
				 u16 *olx_offset)
{
	u8 jmp_bytes[ARCH_MAX_INSN_SIZE];
	enum relocated_call kind = RELOCATED_NOT_A_CALL;

	if (relocated_calls_return_to_origin()) {
		cs_insn *insn = disasm_one_insn(bytes, size, addr);

		/* FIXME: Proper error handling. */
		if (!insn) {
			panic("Could not disassemble relocated instruction");
		}

		kind = classify_relocated_call(insn);

		if (RELOCATED_CALL_INDIRECT == kind) {
			assert(size <= sizeof(jmp_bytes));
			memcpy(jmp_bytes, bytes, size);
			jmp_bytes[insn->detail->x86.encoding.modrm_offset] ^= (0x2 ^ 0x4) << 3;
		}

		disasm_drop_one_insn(insn);
	}

	switch (kind) {
	case RELOCATED_CALL_RELATIVE:
		add_push_return_address(stream, addr + size);
		break;
	case RELOCATED_CALL_INDIRECT:
		add_push_return_address(stream, addr + size);
		bytes = jmp_bytes;
		break;
	default:
		break;
	}

	/*
	 * The push is emitted at the instruction's entry offset; the reverse
	 * map (patch_olx_original_pc) must name the relocated instruction
	 * itself, which is the one that faults on its memory operand.
	 */
	if (RELOCATED_NOT_A_CALL != kind && RELOCATED_CALL_KEPT != kind) {
		u64 offset;

		ensure_olx(olx_stream_current_instruction_offset, stream,
			   &offset);
		*olx_offset = offset;
	}

	ensure_olx(olx_add_instruction_and_relocate,
		   stream,
		   bytes, size, addr,
		   new_landing_pad,
		   state);
}

static void add_resolve_pc_with_register(olx_stream stream,
					 const struct probe_descriptor *pdesc,
					 enum x86_reg reg)
{
	u8 push_reg;
	bool do_andq = false;
	bool rex = false;
	bool rsp_bias = false;

	switch (reg) {
	case X86_REG_AX:
		do_andq = true;
		/* fall through */
	case X86_REG_RAX:
		push_reg = 0x50;
		break;

	case X86_REG_BX:
		do_andq = true;
		/* fall through */
	case X86_REG_RBX:
		push_reg = 0x53;
		break;

	case X86_REG_CX:
		do_andq = true;
		/* fall through */
	case X86_REG_RCX:
		push_reg = 0x51;
		break;

	case X86_REG_DX:
		do_andq = true;
		/* fall through */
	case X86_REG_RDX:
		push_reg = 0x52;
		break;

	case X86_REG_SI:
		do_andq = true;
		/* fall through */
	case X86_REG_RSI:
		push_reg = 0x56;
		break;

	case X86_REG_DI:
		do_andq = true;
		/* fall through */
	case X86_REG_RDI:
		push_reg = 0x57;
		break;
	case X86_REG_SP:
		do_andq = true;
		/* fall through */
	case X86_REG_RSP:
		push_reg = 0x54;
		rsp_bias = true;
		break;

	case X86_REG_BP:
		do_andq = true;
		/* fall through */
	case X86_REG_RBP:
		push_reg = 0x55;
		break;

	case X86_REG_R8W:
		do_andq = true;
		/* fall through */
	case X86_REG_R8:
		rex = true;
		push_reg = 0x50;
		break;

	case X86_REG_R9W:
		do_andq = true;
		/* fall through */
	case X86_REG_R9:
		rex = true;
		push_reg = 0x51;
		break;

	case X86_REG_R10W:
		do_andq = true;
		/* fall through */
	case X86_REG_R10:
		rex = true;
		push_reg = 0x52;
		break;

	case X86_REG_R11W:
		do_andq = true;
		/* fall through */
	case X86_REG_R11:
		rex = true;
		push_reg = 0x53;
		break;

	case X86_REG_R12W:
		do_andq = true;
		/* fall through */
	case X86_REG_R12:
		rex = true;
		push_reg = 0x54;
		break;

	case X86_REG_R13W:
		do_andq = true;
		/* fall through */
	case X86_REG_R13:
		rex = true;
		push_reg = 0x55;
		break;

	case X86_REG_R14W:
		do_andq = true;
		/* fall through */
	case X86_REG_R14:
		rex = true;
		push_reg = 0x56;
		break;

	case X86_REG_R15W:
		do_andq = true;
		/* fall through */
	case X86_REG_R15:
		rex = true;
		push_reg = 0x57;
		break;
	default:
		panic("Unsupported register");
	}
	if (rex) {
		/*
		 * Add the rex prefix to push r8 to r15:
		 *
		 * rex push R
		 */
		u8 rex_push_reg[] = { 0x41, push_reg };
		ensure_olx(olx_add_instruction, stream,
			   &rex_push_reg, sizeof(rex_push_reg));
	} else {
		/*
		 * push R
		 */
		ensure_olx(olx_add_instruction, stream,
			   &push_reg, sizeof(push_reg));
	}

	/*
	 * The value of the RSP register that was pushed is shifted by -128
	 * because of the red-zone preserving.  Shift that back to the real RSP
	 * value.
	 */
	if (rsp_bias) {
		/*
		 * addq $0x80, (%rsp)
		 */
		u8 addq[]= {
			0x48, 0x81, 0x04, 0x24, 0x80, 0x00, 0x00, 0x00,
		};
		ensure_olx(olx_add_instruction, stream,
			   &addq, sizeof(addq));
	}

	/*
	 * The actual register pushed is a 16-bit register, e.g. jmp *%ax.
	 *
	 * Mask the MSB of the 64-bit pushed value.
	 */
	if (do_andq) {
		/*
		 * andq $0xffff, (%rsp)
		 */
		u8 andq[] = {
			0x48, 0x81, 0x24, 0x24, 0xff, 0xff, 0x00, 0x00,
		};
		ensure_olx(olx_add_instruction, stream,
			   &andq, sizeof(andq));
	}
}

static void add_resolve_pc_with_memory(olx_stream stream,
				       const struct probe_descriptor *pdesc,
				       const cs_insn *insn,
				       const cs_x86 *x86)
{

	/*
	 * Push the actual program counter on the stack.  This is made by taking
	 * the original instruction and changing one bit in the REG section of
	 * the Mod R/M byte so that the instruction:
	 *
	 *   jmp *segment:disp(base,scale,index)
	 *
	 * become:
	 *
	 *   push *segment:disp(base,scale,index)
	 */
	u8 push_mem[insn->size + sizeof(s32)];
	size_t total_size;
	const cs_x86_op *op;
	const x86_op_mem *mem;

	op = &x86->operands[0];
	mem = &op->mem;

	assert(X86_OP_MEM == op->type);
	assert(CS_AC_READ == op->access);

	memcpy(&push_mem, insn->bytes, insn->size);

	total_size = insn->size;

	/*
	 * jmp r/m64 is encoded has: FF /4
	 *
	 * call r/m64 is encoded has: FF /2
	 *
	 * which means that the REG bits are set to 0b100 or 0b010.
	 *
	 * push r/m64 is encoded has: FF /6
	 *
	 * which means that the REG bits needs to be 0b110.
	 *
	 * Remove the REG bits and set them so change the instruction to
	 * `push'.
	 */
	push_mem[x86->encoding.modrm_offset] &= ~0b00111000;
	push_mem[x86->encoding.modrm_offset] |= 0b00110000;

	/*
	 * Stack pointer is used as the base.  In that case, the saving
	 * of the red-zone must be canceled out onto the displacement.
	 *
	 * I don't think it is possible for the stack pointer to be used
	 * as the index register in the SIB byte.  Intel manual seems to
	 * mark it as scaled index of "none", that is no scaling.  Lucky
	 * us.
	 */
	assert(X86_REG_RSP != mem->index);

	if (X86_REG_RSP == mem->base) {
		s32 disp = x86->disp + 128;

		size_t disp_offset;

		if (x86->encoding.disp_size) {
			disp_offset = x86->encoding.disp_offset;
		} else {
			disp_offset = total_size;
		}

		memcpy(&push_mem[disp_offset], &disp, sizeof(disp));

		total_size += sizeof(disp) - x86->encoding.disp_size;

		/*
		 * The most significant bit of the Mod bits of the
		 * ModR/M byte must be set to encode a 32-bit
		 * displacement next.
		 */
		push_mem[x86->encoding.modrm_offset] |= 0b10000000;
	}

	assert(total_size <= sizeof(push_mem));

	ensure_olx(olx_add_instruction, stream,
		   &push_mem, total_size);

}

static void add_resolve_pc_with_ret(olx_stream stream,
				    const struct probe_descriptor *pdesc,
				    const cs_insn *insn)
{
	/*
	 * Push the actual program counter on the stack.  Since the program is
	 * already on the stack just before the saving of the red-zone, this can
	 * be done by the following instruction:
	 *
	 *   push 0x80(%rsp)
	 */
	u8 push_rsp[] = {
		0xff, 0xb4, 0x24, 0x80, 0x00, 0x00, 0x00,
	};

	ensure_olx(olx_add_instruction, stream,
		   &push_rsp, sizeof(push_rsp));
}

/*
 * Given INSN is a jump instruction, insert a call to the dynamic generic
 * handler in STREAM, using the probe descriptor PDESC as the base.
 */
static void add_call_to_dynamic_generic_handler(olx_stream stream,
						const struct probe_descriptor *pdesc,
						const cs_insn *insn,
						bool is_ret)
{
	cs_x86 *x86;
	const cs_x86_op *op;

	assert(is_insn_branch(insn, NULL));
	assert(insn->detail);

	x86 = &insn->detail->x86;
	op = &x86->operands[0];

	/*
	 * Immediate jump, we can simply add a call to the generic handler since
	 * the program counter can be determined statically.
	 */
	if ((1 == x86->op_count) && (X86_OP_IMM == op->type)) {
		add_call_to_generic_handler(stream, pdesc, op->imm);
		return;
	}

	/*
	 * Save the red-zone by moving the stack pointer by 128 bytes down,
	 * without affection the flags.
	 */
	{
		u8 prologue[] = {
			/* lea -128(%rsp), %rsp */
			0x48, 0x8d, 0x64, 0x24, 0x80,
		};

		ensure_olx(olx_add_instruction, stream,
			   &prologue, sizeof(prologue));
	}

	if (is_ret) {
		add_resolve_pc_with_ret(stream, pdesc, insn);
	} else {

		/*
		 * Only a plain `ret' instruction can be a branch without any
		 * operand.
		 */
		if (1 != x86->op_count) {
			panic("Wrong assumption made about x86-64 branch "
			      "operands: %zu\n",
			      x86->op_count);
		}

		switch (op->type) {
		case X86_OP_REG:
			add_resolve_pc_with_register(stream, pdesc, op->reg);
			break;
		case X86_OP_MEM:
			/*
			 * FIXME: Proper error handling.
			 *
			 * FF /5 is for far jump.  We don't support those
			 */
			if (0b00101000 == (x86->modrm & 0b00111000)) {
				panic("Libpatch does not support the AROUND "
				      "execution model for far jumps: "
				      "#:address %p #:instruction `%s %s'",
				      insn->address,
				      insn->mnemonic,
				      insn->op_str);
			}
			add_resolve_pc_with_memory(stream, pdesc, insn, x86);
			break;
		default:
			panic("Unknown operand type %d", op->type);
			break;
		}
	}

	/*
	 * Add a constant on the stack, which is the displacement to add to the
	 * caller address in the handler to get the address of the probe
	 * descriptor.
	 */
	{
		struct probe_descriptor olx_descriptor = *pdesc;
		u8 push_disp[] = {
			/* push DISP */
			0x68, -1, -1, -1, -1,
		};

		/*
		 * No need for notrack because the handler has a endbr64
		 * instruction.
		 */
		u8 call_handler[] = {
			/* call *DISP(%rip) */
			0xff, 0x15, -1, -1, -1, -1,
		};

		uptr continuation = branch_via_resolved_target(insn) ?
			cast(uptr, &dynamic_handler_indirect_call) :
			cast(uptr, &dynamic_handler);

		olx_descriptor.real_pc = -1;
		/* Dynamic posts enter C. Protect the entire dispatch, including
		 * the first call on a new thread. Leave the pre descriptor alone.
		 */
		if (olx_descriptor.states & PROBE_STATE_GPR_ONLY) {
			olx_descriptor.states = TRAMPOLINE_DO_XSAVE | TRAMPOLINE_DO_XRESTORE;
		}
		olx_descriptor.states |= PROBE_STATE_POST;

		ensure_olx(olx_add_instruction_referencing_data, stream,
			   &push_disp, sizeof(push_disp),
			   1, OLX_ENCODE32,
			   &olx_descriptor, sizeof(olx_descriptor),
			   alignof(struct probe_descriptor),
			   NULL,
			   -sizeof(call_handler));

		static_assert_pow2(alignof(struct probe_descriptor));

		ensure_olx(olx_add_instruction_referencing_data, stream,
			   &call_handler, sizeof(call_handler),
			   2, OLX_ENCODE32,
			   &continuation, sizeof(uptr), alignof(uptr),
			   NULL,
			   0);
	}
}

/*
 * Decide whether a region instruction prevents this patch from hosting an
 * overlapping child probe.
 *
 * The OLX rebuild path (patch_rebuild_olx_for_overlap) replays the landing pads
 * recorded during the initial build (see record_landing_pad / replay_landing_pad)
 * instead of carving fresh trampoline space.  libolx only requests a landing pad
 * for *relative* branches (CS_GRP_BRANCH_RELATIVE), and those requests are
 * identical between the initial build and the rebuild, so relative branches --
 * jmp, jcc and relative call -- are now safe inside an overlap region.
 *
 * Calls (relative or indirect) also preserve straight-line flow: a call returns,
 * so the rest of the region and the continuation jump remain reachable.
 *
 * What still blocks an overlap is a control-flow instruction that neither falls
 * through nor requests a replayable landing pad: an indirect jump or a ret.
 * Those never return, so any subsequent child probe or the continuation jump in
 * the rebuilt OLX would become unreachable.
 */
static bool patch_region_insn_blocks_overlap(const struct patch_struct *patch, size_t k)
{
	cs_insn *insn;
	cs_detail *detail;
	bool is_call = false;
	bool is_relative = false;
	bool is_control_flow = false;
	bool blocks;

	insn = disasm_one_insn(patch_insn_bytes(patch, k),
			       patch_insn_size(patch, k),
			       patch_insn_addr(patch, k));
	if (!insn) {
		return true;
	}

	detail = insn->detail;
	assert(detail);

	for (size_t gi=0; gi<detail->groups_count; ++gi) {
		switch (detail->groups[gi]) {
		case CS_GRP_CALL:
			is_call = true;
			is_control_flow = true;
			break;
		case CS_GRP_BRANCH_RELATIVE:
			is_relative = true;
			is_control_flow = true;
			break;
		case CS_GRP_JUMP: /* fall through */
		case CS_GRP_RET:
			is_control_flow = true;
			break;
		default:
			break;
		}
	}

	/*
	 * Allow calls (they return) and relative branches (their landing pads
	 * are replayed from the initial build).  Block only non-returning,
	 * non-replayable transfers: indirect jumps and rets.
	 */
	blocks = is_control_flow && !is_call && !is_relative;

	disasm_drop_one_insn(insn);
	return blocks;
}

/*
 * Reject an overlap if any region instruction blocks one.  Shared by
 * patch_check_overlap_supported() (install-time admission) and
 * patch_rebuild_olx_for_overlap() (defensive recheck before the rebuild).
 */
static patch_status patch_region_overlap_blockers(struct patch_struct *patch)
{
	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		if (patch_region_insn_blocks_overlap(patch, k)) {
			return push_error(PATCH_ERR_NOT_SUP,
					  "overlapping patches reject indirect jumps and rets in the region",
					  "#:address %p", cast(void*, patch_insn_addr(patch, k)));
		}
	}

	return PATCH_OK;
}

patch_status patch_check_overlap_supported(struct patch_struct *patch,
					   size_t region_idx,
					   const struct patch_exec_model *exec_model)
{
	if (!patch || region_idx == 0 || region_idx >= patch->region_insns_cnt) {
		return PATCH_ERR_FAIL;
	}

	switch (exec_model->type) {
	case PATCH_EXEC_MODEL_PROBE:
	case PATCH_EXEC_MODEL_PROBE_AROUND:
		break;
	default:
		return push_error(PATCH_ERR_EXEC_MODEL_VIOLATION,
				  "execution model not supported for overlapping patch",
				  "%d", exec_model->type);
	}

	/*
	 * A PROBE_AROUND child emits its post handler after the relocated
	 * instruction (make_patch_olx()).  An emulated call (see
	 * relocated_calls_return_to_origin()) ends with a jump, and its callee
	 * returns straight to the original continuation, so that post handler
	 * would never run: whatever the pre handler changed (a register the
	 * probe untagged, say) would stay changed.  Refuse such a child; the
	 * caller can handle the instruction another way (single-stepping).
	 *
	 * NOTE: a PROBE_AROUND child on a call executed as is (CET shadow
	 * stack, %rsp-relative operand, far call) is still admitted: its post
	 * handler runs when the callee returns to the OLX.  Unlike the region
	 * head, overlap children do not resolve the indirect-branch target
	 * dynamically, so such a child replays the call's operand after its pre
	 * handler; that remains a known limitation.
	 */
	if (PATCH_EXEC_MODEL_PROBE_AROUND == exec_model->type &&
	    relocated_calls_return_to_origin()) {
		cs_insn *insn = disasm_one_insn(patch_insn_bytes(patch, region_idx),
						patch_insn_size(patch, region_idx),
						patch_insn_addr(patch, region_idx));
		enum relocated_call kind;

		/* FIXME: Proper error handling. */
		if (!insn) {
			panic("Could not disassemble relocated instruction");
		}

		kind = classify_relocated_call(insn);
		disasm_drop_one_insn(insn);

		if (RELOCATED_CALL_RELATIVE == kind ||
		    RELOCATED_CALL_INDIRECT == kind) {
			return push_error(PATCH_ERR_NOT_SUP,
					  "overlapping around probe on an emulated call",
					  "#:address %p",
					  cast(void*, patch_insn_addr(patch, region_idx)));
		}
	}

	return patch_region_overlap_blockers(patch);
}

static bool overlap_child_active(const struct patch_struct *patch, size_t k)
{
	return k > 0 && k < patch->region_insns_cnt && patch->overlap_children[k].used;
}

static struct probe_descriptor overlap_child_descriptor(const struct patch_struct *patch,
						       size_t k)
{
	const struct patch_overlap_child *child = &patch->overlap_children[k];

	return (struct probe_descriptor) {
		.states     = patch_probe_descriptor_states_for(patch->dfunc, &child->exec_model,
							  child->gpr_only),
		.ret_offset = patch_ret_offset(patch),
		.procedure  = child->exec_model.probe.procedure,
		.user_data  = child->exec_model.probe.user_data,
		.real_pc    = patch_insn_addr(patch, k),
	};
}

static uptr overlap_child_post_pc(const struct patch_struct *patch, size_t k)
{
	if (k + 1 < patch->region_insns_cnt) {
		return patch_insn_addr(patch, k + 1);
	}

	return patch_end(patch);
}



static void make_patch_olx(struct patch_struct *patch,
			   uptr (*new_landing_pad)(uptr, uptr, int, void *),
			   void *state)
{
	olx_stream stream;
	uptr olx_write;
	u16 *offsets;
	u16 *entry_offsets;
	enum patch_exec_model_type exec_type;
	size_t insns_cnt;

	struct probe_descriptor pdesc = {
		.states     = patch_probe_descriptor_states(patch),
		.ret_offset = patch_ret_offset(patch),
		.procedure  = patch->exec_model.probe.procedure,
		.user_data  = patch->exec_model.probe.user_data,
		.real_pc    = patch_origin(patch),
	};

	u64 ret_offset;
	u64 ret_address;

	exec_type = patch->exec_model.type;

	insns_cnt     = patch->region_insns_cnt;
	offsets       = &patch->arch.olx_offsets[0];
	entry_offsets = &patch->arch.entry_offsets[0];

	ensure_olx(olx_make, &stream);

	/*
	 * We are coming from an absolute jump in trampoline.  endbr64 is
	 * required for CFE support.
	 */
	{
		u8 endbr64[] = { 0xf3, 0x0f, 0x1e, 0xfa };
		ensure_olx(olx_add_instruction, stream,
			   &endbr64, sizeof(endbr64));
	}

	/*
	 * This pass the hand to the handler.  A call is required to protect the
	 * patch flow from the garbage collector.
	 */
	add_call_to_handler(&patch->exec_model, &pdesc, stream, &ret_address);

	/*
	 * Shadow stack, from CFE, needs to be rebalance because the handler has
	 * mutate the stack directly.
	 */
	if (PATCH_EXEC_MODEL_PROBE_RETURN == exec_type) {
		rebalance_shadow_stack(stream, &pdesc, &ret_offset);
	}

	/*
	 * If the execution model is AROUND and the first instruction is a
	 * branching instructions (e.g. jmp, call, ret), the program counter
	 * needs to be resolved and pass down the post handler before actually
	 * executing the instruction.
	 *
	 * In the case of indirect branches, the program counter needs to be
	 * resolve dynamically and thus a probe descriptor needs to be allocate
	 * dynamically also.
	 */
	if (PATCH_EXEC_MODEL_PROBE_AROUND == exec_type) {

		cs_insn *insn;
		bool is_ret;

		insn = disasm_one_insn(patch_insn_bytes(patch, 0),
				       patch_insn_size(patch, 0),
				       patch_insn_addr(patch, 0));

		/* FIXME: Proper error handling. */
		if (!insn) {
			panic("Could not disassemble head instruction of patch");
		}

		if (is_insn_branch(insn, &is_ret)) {
			add_call_to_dynamic_generic_handler(stream,
							    &pdesc,
							    insn,
							    is_ret);

			u64 offset;

			ensure_olx(olx_stream_current_instruction_offset, stream,
				   &offset);

			offsets[0] = entry_offsets[0] = offset;

			if (branch_via_resolved_target(insn)) {

				/*
				 * Do not replay the original call: the post
				 * probe may have invalidated its register or
				 * memory operand.  Call through the resolved
				 * target that dynamic_handler_indirect_call
				 * parked at the top of the red-zone.  The push
				 * of the return address recycles the slot only
				 * after the target has been read.
				 */
				u8 call_via_red_zone[] = {
					/* call *-0x8(%rsp) */
					0xff, 0x54, 0x24, 0xf8,
				};

				/*
				 * Emulated call (see
				 * relocated_calls_return_to_origin()): the
				 * return address goes where the target is
				 * parked, so first copy the target one slot
				 * down.  The red-zone is dead at a call site.
				 */
				u8 move_target_down[] = {
					/* lea -0x8(%rsp), %rsp */
					0x48, 0x8d, 0x64, 0x24, 0xf8,
					/* push (%rsp)           */
					0xff, 0x34, 0x24,
					/* lea 0x10(%rsp), %rsp  */
					0x48, 0x8d, 0x64, 0x24, 0x10,
				};

				u8 jmp_via_red_zone[] = {
					/* jmp *-0x8(%rsp) */
					0xff, 0x64, 0x24, 0xf8,
				};

				if (relocated_calls_return_to_origin()) {
					ensure_olx(olx_add_instruction, stream,
						   &move_target_down,
						   sizeof(move_target_down));
					add_push_return_address(stream,
								patch_insn_addr(patch, 0) +
								patch_insn_size(patch, 0));
					ensure_olx(olx_add_instruction, stream,
						   &jmp_via_red_zone,
						   sizeof(jmp_via_red_zone));
				} else {
					ensure_olx(olx_add_instruction, stream,
						   &call_via_red_zone,
						   sizeof(call_via_red_zone));
				}
			} else {
				relocate_region_insn(stream,
					   patch_insn_bytes(patch, 0),
					   patch_insn_size(patch, 0),
					   patch_insn_addr(patch, 0),
					   new_landing_pad,
					   state, &offsets[0]);
			}
		} else {

			u64 offset;
			uptr pc;

			ensure_olx(olx_stream_current_instruction_offset, stream,
				   &offset);

			offsets[0] = entry_offsets[0] = offset;

			relocate_region_insn(stream,
				   patch_insn_bytes(patch, 0),
				   patch_insn_size(patch, 0),
				   patch_insn_addr(patch, 0),
				   new_landing_pad,
				   state, &offsets[0]);


			if (insns_cnt == 1) {
				pc = patch_end(patch);
			} else {
				pc = patch_insn_addr(patch, 1);
			}

			add_call_to_generic_handler(stream, &pdesc, pc);

		}

		disasm_drop_one_insn(insn);
	} else {

		u64 offset;

		ensure_olx(olx_stream_current_instruction_offset, stream,
			   &offset);

		offsets[0] = entry_offsets[0] = offset;

		relocate_region_insn(stream,
			   patch_insn_bytes(patch, 0),
			   patch_insn_size(patch, 0),
			   patch_insn_addr(patch, 0),
			   new_landing_pad,
			   state, &offsets[0]);
	}

	/*
	 * The head has no overlap child; it enters at its own instruction
	 * (entry_offsets[0], set with offsets[0] above).
	 */

	for (size_t k=1; k<insns_cnt; ++k) {

		u64 offset;
		u64 entry_offset;
		struct probe_descriptor child_pdesc;
		bool has_child = overlap_child_active(patch, k);

		/*
		 * Record where the SIGTRAP forward map (libpatch_on_trap) must
		 * enter the OLX for this instruction.  When the instruction
		 * carries an overlap child, that is the child's pre-handler,
		 * emitted just below, so the probe runs before the instruction;
		 * otherwise it is the instruction itself.  Captured before the
		 * pre-handler so a no-child instruction yields entry == offset.
		 */
		ensure_olx(olx_stream_current_instruction_offset, stream,
			   &entry_offset);

		if (has_child) {
			child_pdesc = overlap_child_descriptor(patch, k);
			add_call_to_handler(&patch->overlap_children[k].exec_model,
					    &child_pdesc, stream, NULL);
		}

		ensure_olx(olx_stream_current_instruction_offset, stream,
			   &offset);

		offsets[k]       = offset;
		entry_offsets[k] = entry_offset;

		relocate_region_insn(stream,
			   patch_insn_bytes(patch, k),
			   patch_insn_size(patch, k),
			   patch_insn_addr(patch, k),
			   new_landing_pad,
			   state, &offsets[k]);

		/*
		 * KNOWN LIMITATION: unlike the region head (which uses
		 * branch_via_resolved_target / dynamic_handler_indirect_call to
		 * route an indirect call through its resolved target), overlap
		 * children always replay the relocated instruction above and
		 * wire a *static* post handler whose real_pc is the instruction's
		 * own address (overlap_child_descriptor / overlap_child_post_pc),
		 * never a dynamically resolved branch target.  So an AROUND child
		 * on an indirect call/branch (admitted once indirect calls stopped
		 * blocking the region) replays the operand -- the fault scenario the
		 * head's resolved-target routing avoids -- and hands the post probe
		 * the static address rather than the resolved target.
		 * Such children are not fully supported.  On an emulated call
		 * the post handler below would be unreachable (the call ends
		 * with a jump), so patch_check_overlap_supported() refuses an
		 * AROUND child there.
		 */
		if (has_child &&
		    PATCH_EXEC_MODEL_PROBE_AROUND == patch->overlap_children[k].exec_model.type) {
			add_call_to_generic_handler(stream, &child_pdesc,
						    overlap_child_post_pc(patch, k));
		}
	}

	/*
	 * Do not add a jump to the program continuation in the OLX buffer if
	 * the last relocated instruction is a relative call/jmp.
	 *
	 * This save a landing pad slot that is not necessary to be used because
	 * it is guaranteed that the relative branch will continue to the
	 * program.
	 */
	switch (patch_insn_bytes(patch, insns_cnt - 1)[0]) {
	case CALL32:
	case JMP32:
		break;
	default:
		patch->arch.continuation_pad =
			add_jmp_to_continuation(stream,
						new_landing_pad, state,
						patch_end(patch));
	}

	u64 total_instruction_byte;

	ensure_olx(olx_stream_current_instruction_offset, stream,
		   &total_instruction_byte);

	ensure_olx(olx_flush, stream,
		   instruction_cache_line_size,
		   make_olx_buffer, &patch->olx_addr,
		   &olx_write,
		   &patch->olx_size);

	if (PATCH_EXEC_MODEL_PROBE_RETURN == exec_type) {
		struct probe_descriptor *pdesc = cast(void *, olx_write) + ret_address;
		pdesc->continuation = patch->olx_addr + ret_offset;
	}

	ensure_olx(olx_drop, stream);
}

struct trampoline_closure {
	ptrdiff_t dist;
	void *trampoline_head;
	void *trampoline_entry;
	size_t head_size;
	size_t entry_size;
};

/* Encode relative to the executable view and emit through the writable one. */
static struct wxe_addr reserve_landing_pad(struct trampoline_closure *c,
					   size_t size)
{
	struct wxe_addr addr;

	if (c->entry_size >= size) {
		addr.wr = cast(uptr, c->trampoline_entry);
		c->trampoline_entry += size;
		c->entry_size       -= size;
	} else if (c->head_size >= size) {
		addr.wr = cast(uptr, c->trampoline_head);
		c->trampoline_head += size;
		c->head_size       -= size;
	} else {
		panic("Unmet strong condition for trampoline layout");
	}

	addr.ex = addr.wr + c->dist;
	return addr;
}

static uptr push_jump_landing_pad(uptr continuation,
				  void *state)
{
	struct wxe_addr origin = reserve_landing_pad(state, sizeof(struct landing_pad));
	ptrdiff_t disp = continuation - (origin.ex + sizeof(struct landing_pad));

	/* A distant trampoline may reach the site but not a branch target. */
	if (disp < ARCH_MAX_NEG_JMP_REL || disp > ARCH_MAX_POS_JMP_REL) {
		return 0;
	}

	struct landing_pad pad = {
		.endbr64    = { 0xf3, 0x0f, 0x1e, 0xfa },
		.jmp_opcode = JMP32,
		.jmp_disp   = disp,
	};

	memcpy(cast(void *, origin.wr), &pad, sizeof(pad));

	return origin.ex;
}

static uptr push_call_landing_pad(uptr source,
				  uptr continuation,
				  void *state)
{
	struct wxe_addr origin = reserve_landing_pad(state, sizeof(struct call_landing_pad));
	ptrdiff_t call_disp, jmp_disp;

	call_disp = continuation - (origin.ex + sizeof(struct call_landing_pad) - JMP_INSN_SIZE);
	jmp_disp = source - (origin.ex + sizeof(struct call_landing_pad));

	if (call_disp < ARCH_MAX_NEG_JMP_REL || call_disp > ARCH_MAX_POS_JMP_REL ||
	    jmp_disp < ARCH_MAX_NEG_JMP_REL || jmp_disp > ARCH_MAX_POS_JMP_REL) {
		return 0;
	}

	struct call_landing_pad pad = {
		.endbr64    = { 0xf3, 0x0f, 0x1e, 0xfa },
		.call.opcode = CALL32,
		.call.disp  = call_disp,
		.jmp.opcode = JMP32,
		.jmp.disp   = jmp_disp,
	};

	memcpy(cast(void *, origin.wr), &pad, sizeof(pad));

	return origin.ex;
}

/*
 * A relocated relative call reaches its landing pad through a jump.  When
 * relocated calls are emulated (see relocated_calls_return_to_origin()), the
 * OLX has already pushed the original return address, so the pad only jumps to
 * the callee.  Otherwise the pad performs the call itself and jumps back to the
 * original continuation when the callee returns.
 */
static uptr push_landing_pad(uptr source,
			     uptr continuation,
			     int is_call,
			     void *state)
{
	if (is_call && !relocated_calls_return_to_origin()) {
		return push_call_landing_pad(source, continuation, state);
	}

	return push_jump_landing_pad(continuation, state);
}

/*
 * Wraps push_landing_pad during the initial build to record every allocated
 * landing pad in the patch.  An overlap rebuild later replays these via
 * replay_landing_pad() instead of carving new trampoline space.
 */
struct landing_pad_failure {
	bool failed;
	uptr source;
	uptr continuation;
	int is_call;
};

struct landing_pad_recorder {
	struct trampoline_closure *closure;
	struct patch_struct       *patch;
	struct landing_pad_failure failure;
};

static void landing_pad_failure_set(struct landing_pad_failure *failure,
				    uptr source, uptr continuation,
				    int is_call)
{
	if (failure->failed) {
		return;
	}

	failure->failed = true;
	failure->source = source;
	failure->continuation = continuation;
	failure->is_call = is_call;
}

static patch_status push_landing_pad_failure(const char *message,
					     const struct landing_pad_failure *failure)
{
	return push_error(PATCH_ERR_FAIL,
			  message,
			  "#:source %p #:continuation %p #:is-call %d",
			  cast(void*, failure->source),
			  cast(void*, failure->continuation),
			  failure->is_call);
}

static uptr record_landing_pad(uptr source,
			       uptr continuation,
			       int is_call,
			       void *state)
{
	struct landing_pad_recorder *r = state;
	struct patch_struct_arch *arch = &r->patch->arch;
	uptr pad;

	if (r->failure.failed) {
		return continuation;
	}

	if (arch->landing_pads_cnt >= array_size(arch->landing_pads)) {
		landing_pad_failure_set(&r->failure, source, continuation, is_call);
		return continuation;
	}

	pad = push_landing_pad(source, continuation, is_call, r->closure);
	if (!pad) {
		landing_pad_failure_set(&r->failure, source, continuation, is_call);
		return continuation;
	}

	struct landing_pad_record *rec =
		&arch->landing_pads[arch->landing_pads_cnt++];
	rec->source       = source;
	rec->continuation = continuation;
	rec->is_call      = is_call;
	rec->pad          = pad;

	return pad;
}

static patch_status connect_patch_flow(struct patch_struct *patch)
{
	struct trampoline_closure closure;
	void *resolve_olx_address;
	size_t address_padding;
	u8 jmp_olx[] = {
		0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	};

	closure.dist             = patch->trampoline.ex - patch->trampoline.wr;
	closure.trampoline_entry = cast(void *, patch->trampoline.wr);
	closure.trampoline_head  = cast(void *, ((patch->trampoline.wr / instruction_cache_line_size) *
						 instruction_cache_line_size));

	/*
	 * The head size is the the amount of space before the entrypoint in the
	 * trampoline slot.
	 */
	assert(closure.trampoline_entry >= closure.trampoline_head);
	closure.head_size = fast_modpow2(cast(u64, closure.trampoline_entry),
					 instruction_cache_line_size);

	/*
	 * The entry size if the amount of space that the entrypoint can take in
	 * the trampoline slot.
	 */
	assert(instruction_cache_line_size >= closure.head_size);
	closure.entry_size = instruction_cache_line_size - closure.head_size;

	/*
	 * The address padding is the padding to add to the trampoline
	 * entrypoint + the sizeof the jump to the OLX buffer so that the
	 * target address is naturally aligned.
	 */
	address_padding = pow2_padding(cast(uptr, closure.trampoline_entry + sizeof(jmp_olx)),
				       alignof(uptr));

	/*
	 * The entrypoint has enought space to fit the jump to the OLX buffer,
	 * the padding and the OLX buffer naturally aligned.
	 *
	 * Otherwise, ensure that the head size (the size before the trampoline
	 * entrypoint) has enought space to fit the OLX address.
	 */
	if (closure.entry_size >= sizeof(jmp_olx) + address_padding + sizeof(patch->olx_addr)) {

		/*
		 * The OLX address will be stored after the padding.
		 */
		s32 disp = address_padding;

		memcpy(&jmp_olx[2], &disp, sizeof(disp));
		memcpy(closure.trampoline_entry, &jmp_olx, sizeof(jmp_olx));

		closure.trampoline_entry += sizeof(jmp_olx) + address_padding;
		closure.entry_size       -= sizeof(jmp_olx) + address_padding;

		resolve_olx_address = closure.trampoline_entry;

		closure.trampoline_entry += sizeof(patch->olx_addr);
		closure.entry_size       -= sizeof(patch->olx_addr);

	} else if (closure.head_size >= sizeof(patch->olx_addr)) {

		/*
		 * The OLX address will be stored at the trampoline head.
		 */
		s32 disp = (closure.trampoline_head -
			    (closure.trampoline_entry + sizeof(jmp_olx)));

		memcpy(&jmp_olx[2], &disp, sizeof(disp));
		memcpy(closure.trampoline_entry, &jmp_olx, sizeof(jmp_olx));

		closure.trampoline_entry += sizeof(jmp_olx);
		closure.entry_size       -= sizeof(jmp_olx);

		resolve_olx_address = closure.trampoline_head;

		closure.trampoline_head += sizeof(patch->olx_addr);
		closure.head_size       -= sizeof(patch->olx_addr);
	} else {
		panic("Unmet hard condition about trampoline layout.");
	}

	/*
	 * Ensure natural alignment of OLX address.
	 */
	assert(cast(uptr, resolve_olx_address) % alignof(uptr) == 0);

	patch->arch.olx_resolver_wr = cast(uptr, resolve_olx_address);

	{
		struct landing_pad_recorder recorder = {
			.closure = &closure,
			.patch   = patch,
		};

		patch->arch.landing_pads_cnt = 0;
		make_patch_olx(patch, record_landing_pad, &recorder);
		if (recorder.failure.failed) {
			if (patch->olx_size > 0) {
				drop_olx_buffer(cast(void*, patch->olx_addr),
						patch->olx_size);
				patch->olx_addr = 0;
				patch->olx_size = 0;
			}
			return push_landing_pad_failure(
				"cannot encode or record trampoline landing pad",
				&recorder.failure);
		}
	}

	/*
	 * Resolve OLX address.
	 */
	memcpy(resolve_olx_address, &patch->olx_addr,
	       sizeof(patch->olx_addr));

	return PATCH_OK;
}

struct landing_pad_replayer {
	struct patch_struct *patch;
	struct landing_pad_failure failure;
};

static uptr replay_landing_pad(uptr source,
			       uptr continuation,
			       int is_call,
			       void *state)
{
	struct landing_pad_replayer *r = state;
	struct patch_struct *patch = r->patch;
	const struct patch_struct_arch *arch = &patch->arch;

	if (r->failure.failed) {
		return continuation;
	}

	/*
	 * An overlap rebuild relocates exactly the same region instructions as
	 * the initial build, so libolx requests an identical set of landing pads
	 * (same source, continuation and is_call).  We have no fresh trampoline
	 * space to carve new pads from, so we replay the pads recorded during the
	 * initial build (record_landing_pad).  A lookup miss means the rebuild
	 * diverged from the initial build; report that to the patch manager
	 * before publishing the rebuilt OLX buffer.
	 */
	for (size_t i=0; i<arch->landing_pads_cnt; ++i) {
		const struct landing_pad_record *rec = &arch->landing_pads[i];
		if (rec->source == source &&
		    rec->continuation == continuation &&
		    rec->is_call == is_call) {
			return rec->pad;
		}
	}

	landing_pad_failure_set(&r->failure, source, continuation, is_call);
	return continuation;
}

static void retire_replaced_olx(struct patch_struct *patch,
				uptr olx_addr, size_t olx_size,
				struct patch_olx_snapshot *snap)
{
	struct pflow *pflow;

	if (olx_addr == 0 || olx_size == 0) {
		return;
	}

	pflow = make_pflow();
	chain_pflow(pflow, olx_addr, olx_size);

	annotate_patch_olx_pflow(pflow, patch, snap);

	gc_mark(pflow);
}

patch_status patch_rebuild_olx_for_overlap(struct patch_struct *patch)
{
	uptr old_olx_addr;
	size_t old_olx_size;
	struct patch_olx_snapshot *old_snap;
	u16 old_olx_offsets[ARCH_MAX_REGION_INSN];
	u16 old_entry_offsets[ARCH_MAX_REGION_INSN];
	uptr old_continuation_pad;
	struct landing_pad_replayer replayer = {
		.patch = patch,
	};

	if (!patch || patch->arch.olx_resolver_wr == 0) {
		return PATCH_ERR_FAIL;
	}

	{
		patch_status ret = patch_region_overlap_blockers(patch);
		if (PATCH_OK != ret) {
			return ret;
		}
	}

	old_olx_addr = patch->olx_addr;
	old_olx_size = patch->olx_size;
	old_snap     = patch->olx_snapshot;
	old_continuation_pad = patch->arch.continuation_pad;
	memcpy(old_olx_offsets, patch->arch.olx_offsets, sizeof(old_olx_offsets));
	memcpy(old_entry_offsets, patch->arch.entry_offsets, sizeof(old_entry_offsets));

	make_patch_olx(patch, replay_landing_pad, &replayer);
	if (replayer.failure.failed) {
		uptr failed_olx_addr = patch->olx_addr;
		size_t failed_olx_size = patch->olx_size;

		if (failed_olx_size > 0) {
			drop_olx_buffer(cast(void*, failed_olx_addr),
					failed_olx_size);
		}

		patch->olx_addr = old_olx_addr;
		patch->olx_size = old_olx_size;
		patch->arch.continuation_pad = old_continuation_pad;
		memcpy(patch->arch.olx_offsets, old_olx_offsets,
		       sizeof(old_olx_offsets));
		memcpy(patch->arch.entry_offsets, old_entry_offsets,
		       sizeof(old_entry_offsets));

		return push_landing_pad_failure(
			"overlap OLX rebuild requires an unrecorded landing pad",
			&replayer.failure);
	}

	/*
	 * Publish the new OLX mapping snapshot for concurrent fault-handler
	 * readers (the SIGTRAP forward map and the reverse map) before swinging
	 * the live trampoline over to the new buffer.  Both old and new buffers
	 * stay mapped until the old one is retired below, so readers observing
	 * either snapshot resolve to a live buffer.
	 */
	publish_olx_snapshot(patch);

	/*
	 * Publish the new OLX buffer to the live trampoline with a single atomic
	 * release store.  This slot is read concurrently by the `jmp *DISP(%rip)'
	 * of the live trampoline, so a torn (multi-store) update could dispatch a
	 * thread to a bogus address.  The slot is naturally aligned (see the
	 * alignof(uptr) assertion in connect_patch_flow()), so the store is a
	 * single mov.
	 */
	__atomic_store_n(cast(uptr *, patch->arch.olx_resolver_wr),
			 patch->olx_addr, __ATOMIC_RELEASE);
	sync_cores();

	retire_replaced_olx(patch, old_olx_addr, old_olx_size, old_snap);
	return PATCH_OK;
}

static void compute_patch_window(struct patch_struct *patch, size_t nop_pad)
{
	size_t i, max_i, total_size;

	max_i = patch->dfunc->insns_cnt - patch->dfunc_insn_offset;

	if (max_i > ARCH_MAX_REGION_INSN) {
		max_i = ARCH_MAX_REGION_INSN;
	}

	patch->region_insns_cnt = 1;

	total_size = patch_insn_size(patch, 0) - nop_pad;

	for (i=1; i<max_i && total_size < CALL_INSN_SIZE; ++i) {
		struct insn *insn = patch_insn(patch, i);
		if (!is_insn_patchable(insn)) {
			break;
		}
		total_size += insn->size;
	}

	patch->region_insns_cnt = i;

	assert(patch_size(patch) == total_size + nop_pad);
}

static bool try_fit(struct patch_struct *patch)
{
	const struct jmp_pattern *pattern = &any_jmp_pattern;
	bool ret;

	ret = false;

	if ((1 != patch->region_insns_cnt) ||
	    (patch_size(patch) < CALL_INSN_SIZE)) {
		goto out;
	}

	ret = try_acquire_trampoline(NULL, patch, pattern, 0, NULL);

	if (ret) {
		patch->arch.algo = ARCH_ALGO_FIT;
	}
out:
	return ret;
}

static u8 fix_bytes[] = {
	0xcc,
	0xf1,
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
	0xce,
	0xd4,
	0xd5,
	0xea,
};

static bool do_try_nop_jmp_fit(struct patch_struct *patch)
{
	const struct jmp_pattern *pattern = &any_jmp_pattern;
	uptr nop_begin;
	size_t nop_size;
	struct wxe_addr wxe_hole;
	s32 jmp_off;
	size_t hole_size;
	bool ret;

	hole_size = CALL_INSN_SIZE - patch_size(patch);

	ret = dwarf_acquire_hole(patch_origin(patch) + 1,
				 hole_size,
				 &nop_begin, &nop_size);

	if (!ret) {
		goto out;
	}

	ret = try_acquire_trampoline(NULL, patch, pattern, 0, NULL);

	if (!ret) {
		dwarf_release_hole(nop_begin, nop_size);
		goto out;
	}

	patch->arch.algo      = ARCH_ALGO_NOP_JMP_FIT;
	patch->arch.nop_pad   = 0;
	patch->arch.nop_off   = 0;
	patch->arch.nop_begin = nop_begin;
	patch->arch.nop_size  = nop_size;

	wxe_addresses_pair(&wxe_hole, nop_begin);

	jmp_off = (patch->trampoline.ex -
		   patch_origin(patch) -
		   JMP_INSN_SIZE);

	/* Skip bytes from instruction */
	jmp_off >>= (JMP_INSN_SIZE - 1) - hole_size;

	memcpy(cast(void*, wxe_hole.wr), cast(void*, &jmp_off), hole_size);
out:
	return ret;
}

static bool try_nop_jmp_fit(struct patch_struct *patch)
{
	/*
	 * Only do this algorithm if the patch origin is at the last
	 * instruction.
	 */
	if (1 != patch->region_insns_cnt ||
	    patch->dfunc_insn_offset != patch->dfunc->insns_cnt - 1) {
		return false;
	}

	return do_try_nop_jmp_fit(patch);
}

static bool try_nop_jmp(struct patch_struct *patch, bool allow_trap)
{
	bool success;
	size_t nop_size;
	uptr nop_begin;
	uptr base;
	uptr target;
	s16 off;
	s32 big_off;
	size_t region_insns_cnt;
	const struct jmp_pattern *pattern = &any_jmp_pattern;
	struct wxe_addr tgt_addr;
	size_t left;
	enum patch_arch_algo algo = ARCH_ALGO_NONE;

	success = false;
	region_insns_cnt = 1;
	base = patch_origin(patch) + 2;

	/* Our single instruction is large enough. */
	if (patch_insn_size(patch, 0) >= 2) {
		goto fit;
	}

	left = (patch->dfunc->insns_cnt -
		patch->dfunc_insn_offset -
		1);

	if (left < 1) {
		goto out;
	}

	if (!is_insn_patchable(patch_insn(patch, 1))) {
		goto out;
	}

	region_insns_cnt = 2;

	/* Alias */
	off     = cast(s8, patch_insn(patch, 1)->bytes[0]);
	target  = base + off;
	success = dwarf_acquire_hole(target, JMP_INSN_SIZE, &nop_begin, &nop_size);

	if (success){
		algo = ARCH_ALGO_NOP_JMP_ALIAS;
		goto found_hole;
	}

	if (!allow_trap) {
		success = false;
		goto out;
	}

	/* Punning */
	for (size_t i=0; i<array_size(fix_bytes); ++i) {
		off     = cast(s8, fix_bytes[i]);
		target  = base + off;
		success = dwarf_acquire_hole(target, JMP_INSN_SIZE,
					     &nop_begin, &nop_size);
		if (success) {
			algo = ARCH_ALGO_NOP_JMP_PUNNING;
			goto found_hole;
		}
	}

	success = false;

	goto out;
fit:
	for (off=-128; off<128; ++off) {
		target  = base + off;
		success = dwarf_acquire_hole(target, JMP_INSN_SIZE,
					     &nop_begin, &nop_size);
		if (success) {
			algo = ARCH_ALGO_NOP_JMP_ALIAS;
			goto found_hole;
		}
	}

	success = false;

	goto out;

found_hole:

	assert(algo != ARCH_ALGO_NONE);

	success = try_acquire_trampoline(cast(void*, target + JMP_INSN_SIZE),
					 patch,
					 pattern,
					 0, NULL);

	if (!success) {
		dwarf_release_hole(nop_begin, nop_size);
		goto out;
	}

	big_off = patch->trampoline.ex - target - JMP_INSN_SIZE;

	wxe_addresses_pair(&tgt_addr, target);

	/* Only the reserved jump bytes belong to this patch. */

	store_jmp(cast(uptr, tgt_addr.wr));
	memcpy(cast(void*, tgt_addr.wr + 1), &big_off, sizeof(big_off));

	patch->arch.algo      = algo;
	patch->arch.nop_pad   = 0;
	patch->arch.nop_off   = off;
	patch->arch.nop_begin = nop_begin;
	patch->arch.nop_size  = nop_size;
	patch->region_insns_cnt = region_insns_cnt;
out:
	return success;
}

static bool do_try_alias(struct patch_struct *patch, size_t padding,
			 struct demand_budget *budget)
{
	bool success;
	struct jmp_pattern pattern;
	size_t k;

	success = false;

	compute_patch_window(patch, padding);

	if (patch_size(patch) - padding < JMP_INSN_SIZE) {
		goto out;
	}

	k = 0;

	/* Any bytes for first instruction. */
	assert(patch_insn_size(patch, 0) >= padding + 1U);
	for (size_t j=0; j<patch_insn_size(patch, 0) - padding - 1U; ++j) {
		assert(k < ARCH_JMP_PATTERN_BYTE_CNT);
		pattern.bytes[k++].type = PATTERN_ANY;
	}

	for (size_t i=1; i<patch->region_insns_cnt; ++i) {

		struct insn *insn = patch_insn(patch, i);

		for (size_t j=0; j<insn->size; ++j) {

			assert(k < ARCH_JMP_PATTERN_BYTE_CNT);

			pattern.bytes[k].type      = PATTERN_FIX;
			pattern.bytes[k].bytes_cnt = 1;
			pattern.bytes[k].any_of    = &insn->bytes[j];
			++k;

			if (k == ARCH_JMP_PATTERN_BYTE_CNT) {
				goto good_pattern;
			}
		}
	}

	goto bad_pattern;

good_pattern:
	success = try_acquire_trampoline(NULL, patch, &pattern, padding, budget);

	if (success) {
		patch->arch.algo    = ARCH_ALGO_ALIAS;
		patch->arch.nop_pad = padding;
	}

bad_pattern:
out:
	return success;
}

static bool do_try_punning(struct patch_struct *patch, size_t padding,
			   struct demand_budget *budget)
{
	struct jmp_pattern pattern;
	bool success;
	size_t k;
	success = false;

	compute_patch_window(patch, padding);

	if (patch_size(patch) - padding < JMP_INSN_SIZE) {
		goto out;
	}

	/* Creating pattern. */
	k = 0;

	/* First instruction is any. */
	for (size_t j=0; j<patch_insn_size(patch, 0) - padding - 1U; ++j) {
		assert(k < ARCH_JMP_PATTERN_BYTE_CNT);
		pattern.bytes[k++].type = PATTERN_ANY;
	}

	for (size_t i=1; i<patch->region_insns_cnt && k < ARCH_JMP_PATTERN_BYTE_CNT; ++i) {

		const struct insn *insn;

		insn = patch_insn(patch, i);

		if (k == ARCH_JMP_PATTERN_BYTE_CNT) {
			break;
		}

		/* Head is fix for first byte of each instruction. */
		pattern.bytes[k].type = PATTERN_FIX;
		pattern.bytes[k].bytes_cnt = array_size(fix_bytes);
		pattern.bytes[k].any_of = fix_bytes;

		++k;

		/* Rest of the instruction is anything. */
		for (size_t bi=1; bi<insn->size; ++bi) {
			if (k == ARCH_JMP_PATTERN_BYTE_CNT) {
				break;
			}
			pattern.bytes[k++].type = PATTERN_ANY;
		}
	}

	assert(k == ARCH_JMP_PATTERN_BYTE_CNT);

	success = try_acquire_trampoline(NULL, patch, &pattern, padding, budget);

	if (success) {
		patch->arch.algo    = ARCH_ALGO_PUNNING;
		patch->arch.nop_pad = padding;
	}
out:
	return success;
}

static bool try_alias(struct patch_struct *patch,
		      struct demand_budget *budget)
{
	if (patch_size(patch) < JMP_INSN_SIZE) {
		return false;
	}

	for (size_t padding=0; padding<patch_insn_size(patch, 0); ++padding) {
		if (do_try_alias(patch, padding, budget)) {
			return true;
		}
	}

	return false;
}

static bool try_punning(struct patch_struct *patch, bool allow_trap,
			struct demand_budget *budget)
{
	if (!allow_trap) {
		return false;
	}

	for (size_t padding=0; padding<patch_insn_size(patch, 0); ++padding) {
		if (do_try_punning(patch, padding, budget)) {
			return true;
		}
	}

	return false;
}

static bool try_trap(struct patch_struct *patch)
{

	patch->region_insns_cnt = 1;
	patch->arch.algo        = ARCH_ALGO_TRAP;

	return acquire_any_trampoline(instruction_cache_line_size - JMP_ABS_SIZE,
				      cast(void*, patch_origin(patch)),
				      &patch->trampoline.wr, &patch->trampoline.ex);
}

static bool do_make_patch_arch(struct patch_struct *patch,
			       const struct patch_attr *attr)
{
	bool allow_trap;
	struct demand_budget budget = {
		.windows_left = 64,
		.maps_left = 16,
	};

	if (PATCH_TRAP_POLICY_FORCE == attr->trap_policy) {
		return try_trap(patch);
	}

	if (patch_insn_size(patch, 0) >= JMP_INSN_SIZE) {
		return try_fit(patch);
	}

	allow_trap = PATCH_TRAP_POLICY_ALLOW == attr->trap_policy;

	if (try_nop_jmp_fit(patch) ||
	    try_alias(patch, NULL) ||
	    try_nop_jmp(patch, allow_trap) ||
	    try_punning(patch, allow_trap, NULL)) {
		return true;
	}

	/*
	 * Short instructions followed by one-byte instructions, such as
	 * `movzbl 0x8(%rax),%eax; pop %rbp; ret', fix the high bytes of the
	 * displacement to windows that no static pool reaches.  Retry with
	 * pools mapped there.
	 */
	return try_alias(patch, &budget) ||
		try_punning(patch, allow_trap, &budget);
}

static bool check_head(const struct patch_struct *patch)
{
	return is_insn_patchable(patch_insn(patch, 0));
}

static void ensure_correctness(struct patch_struct *patch)
{
	/* Check for illegal instructions. */
	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		if (!is_insn_patchable(patch_insn(patch, k))) {
			panic("patch include none patchable instruction");
		}
	}
}

#define MIN_CFA_OFFSET 0x00
#define MAX_CFA_OFFSET 0xff

patch_status make_patch_arch(struct patch_struct *patch,
			     const struct patch_attr *attr)
{
	patch_status ret = PATCH_BUG;
	bool success;

	patch->arch.algo = ARCH_ALGO_NONE;

	/*
	 * Check if the CFA is defined for the instruction if the execution
	 * model is a return probe.
	 */
	if (PATCH_EXEC_MODEL_PROBE_RETURN == patch->exec_model.type) {

		s64 offset;

		if (!patch_cfa_defined(patch)) {
			ret = push_error(PATCH_ERR_EXEC_MODEL_VIOLATION,
					 "cannot determine CFA offset at address",
					 "#:address %p",
					 cast(void*, patch_origin(patch)));
			goto out;
		}

		offset = patch_cfa_offset(patch);

		if (offset < MIN_CFA_OFFSET || offset > MAX_CFA_OFFSET) {
			ret = push_error(PATCH_ERR_EXEC_MODEL_VIOLATION,
					 "could not encode CFA offset in probe descriptor",
					 "#:cfa-offset %" PRIi64,
					 offset);
			goto out;
		}
	}

	if (!check_head(patch)) {
		ret = PATCH_ERR_FAIL;
		goto out;
	}

	compute_patch_window(patch, 0);

	success = do_make_patch_arch(patch, attr);

	if (success) {
		ensure_correctness(patch);

		ret = connect_patch_flow(patch);
		if (PATCH_OK != ret) {
			drop_patch_arch_immediate(patch);
			goto out;
		}

		ret = PATCH_OK;
	} else {
		ret = PATCH_ERR_FAIL;
	}
out:
	return ret;
}

static void drop_patch_arch_immediate(struct patch_struct *patch)
{
	switch (patch->arch.algo) {
	case ARCH_ALGO_NOP_JMP_ALIAS: /* fall through*/
	case ARCH_ALGO_NOP_JMP_PUNNING:	/* fall through*/
	case ARCH_ALGO_NOP_JMP_FIT:
		dwarf_release_hole(patch->arch.nop_begin,
				   patch->arch.nop_size);
		break;
	default:
		break;
	}

	if (patch->trampoline.ex) {
		release_trampoline(cast(void*, patch->trampoline.ex));
	}

	if (patch->olx_size > 0) {
		drop_olx_buffer(cast(void*, patch->olx_addr),
				patch->olx_size);
	}
}

struct pflow *drop_patch_arch(struct patch_struct *patch)
{
	struct pflow *pflow;

	if (ARCH_ALGO_NONE == patch->arch.algo) {
		assert(patch->olx_size == 0);
		return NULL;
	}

	if (PATCH_DISABLED == patch->last_state) {
		drop_patch_arch_immediate(patch);
		return NULL;
	}

	pflow = make_pflow();

	switch (patch->arch.algo) {
	case ARCH_ALGO_NOP_JMP_ALIAS: /* fall through*/
	case ARCH_ALGO_NOP_JMP_PUNNING: /* fall through*/
	case ARCH_ALGO_NOP_JMP_FIT:
		chain_pflow(pflow,
			    patch->arch.nop_begin,
			    patch->arch.nop_size);
		break;
	default:
		break;
	}

	if (patch->trampoline.ex) {
		chain_pflow(pflow,
			    patch->trampoline.ex,
			    instruction_cache_line_size);
	}

	if (patch->olx_size > 0) {
		chain_pflow(pflow,
			    patch->olx_addr,
			    patch->olx_size);
	}

	return pflow;
}

static const char *algorithm_to_string(enum patch_arch_algo algo)
{
	switch (algo) {
	case ARCH_ALGO_NONE:
		panic("trying to dump invalid patch");
		break;
	case ARCH_ALGO_FIT:
		return "fit";
	case ARCH_ALGO_PUNNING:
		return "punning";
	case ARCH_ALGO_ALIAS:
		return "alias";
	case ARCH_ALGO_NOP_JMP_ALIAS:
		return "nop-jump-alias";
	case ARCH_ALGO_NOP_JMP_PUNNING:
		return "nop-jump-punning";
	case ARCH_ALGO_NOP_JMP_FIT:
		return "nop-jump-fit";
	case ARCH_ALGO_TRAP:
		return "trap";
	}

	panic("invalid value for algorithm: %d", algo);
}

void dump_patch_struct_arch(const struct patch_struct *patch, FILE *fp)
{
	fprintf(fp,
		"\t#:algorithm          %s\n",
		algorithm_to_string(patch->arch.algo));
}

const char *arch_patch_algorithm(const struct patch_struct *patch)
{
	return algorithm_to_string(patch->arch.algo);
}
