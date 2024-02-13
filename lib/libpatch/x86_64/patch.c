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
#include <sys/types.h>

#include <olx/olx.h>

#include "arch/dwarf.h"
#include "arch/dynamic.h"
#include "arch/internal.h"
#include "arch/probe.h"
#include "core/const.h"
#include "core/gc.h"
#include "core/last-error.h"
#include "core/olx.h"
#include "core/patch.h"
#include "core/thread.h"
#include "core/trampoline.h"
#include "core/wxe.h"
#include "sys/membarrier.h"

#define INT3     0xcc
#define JMP8     0xeb
#define JMP32    0xe9
#define NOP      0x90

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

	/*
	 * Fill in any NOP padding if any.
	 */
	k = 0;
	for (k=0; k<patch->arch.nop_pad; ++k) {
		region[k] = NOP;
	}

	switch (patch->arch.algo) {
	case ARCH_ALGO_NONE:
		panic("wrong logic");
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
	case ARCH_ALGO_TRAP:
		assert(k == 0);
		memset(&region[k], INT3, patch_size(patch));
		k += patch_size(patch);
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
				olx_offset = patch->arch.olx_offsets[i];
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

static u64 patch_trampoline_size(const struct patch_struct *patch)
{
	const u64 jmp_olx_size = 6 + 8;
	const u64 landing_pad_size = 9;
	u64 landing_pad;
	u8 bytes[ARCH_MAX_REGION_SIZE];
	size_t bytes_size;

	bytes_size = 0;
	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		assert(bytes_size < ARCH_MAX_INSN_SIZE);
		memcpy(bytes + bytes_size,
		       patch_insn_bytes(patch, k),
		       patch_insn_size(patch, k));
		bytes_size += patch_insn_size(patch, k);
	}

	(void) olx_count_relative_relocation(bytes,
					     bytes_size,
					     &landing_pad);

	return jmp_olx_size + landing_pad_size * (landing_pad + 1);
}

static u8 patch_probe_descriptor_states(const struct patch_struct *patch)
{
	u8 states = 0;

	if ((patch->exec_model.probe.read_registers & PATCH_REGS_X86_64_EXTENDED)) {
		states |= TRAMPOLINE_DO_XSAVE;
	}

	if (patch->exec_model.probe.write_registers & PATCH_REGS_X86_64_EXTENDED) {
		states |= TRAMPOLINE_DO_XSAVE | TRAMPOLINE_DO_XRESTORE;
	}

	if (patch->dfunc->arch.touch_extended_states) {
		if (patch->exec_model.probe.clobber_registers & PATCH_REGS_X86_64_EXTENDED) {
			states |= TRAMPOLINE_DO_XSAVE | TRAMPOLINE_DO_XRESTORE;
		}
	}

	return states;
}

static bool try_acquire_trampoline(struct patch_struct *patch,
				   struct jmp_pattern *pattern,
				   size_t origin_offset,
				   size_t trampoline_size)
{
	void *base;

	base = cast(void*, (patch_origin(patch) +
			    origin_offset +
			    CALL_INSN_SIZE));

	patch->trampoline.ex = 0;
	patch->trampoline.wr = 0;

	assert(instruction_cache_line_size >= trampoline_size);

	return acquire_trampoline(instruction_cache_line_size -
				  trampoline_size,
				  base,
				  pattern,
				  &patch->trampoline.wr,
				  &patch->trampoline.ex);
}

#define ensure_olx(fn, ...)				\
	if (OLX_OK != fn(__VA_ARGS__)) panic(#fn)

__notnull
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

		ensure_olx(olx_align_next_data, stream,
			   offsetof(struct probe_descriptor, align_label));

		ensure_olx(olx_add_instruction_referencing_data, stream,
			   &push, sizeof(push),
			   1, OLX_ENCODE32,
			   &olx_descriptor, sizeof(olx_descriptor),
			   -sizeof(call_handler));
	}

	continuation = cast(uptr, &generic_handler);

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &call_handler, sizeof(call_handler),
		   2, OLX_ENCODE32,
		   &continuation, sizeof(uptr),
		   0);
}

struct landing_pad {
	u8 endbr64[4];
	union {
		u8 jmp32[5];
		struct {
			u8  jmp_opcode;
			s32 jmp_disp;
		} __packed;
	};
} __packed;

static_assert(sizeof(struct landing_pad) == 9,
	      "wrong sizeof landing pad");

static uptr push_landing_pad(olx_stream stream,
			     uptr base_address,
			     uptr continuation)
{
	uptr origin;
	ptrdiff_t disp;

	ensure_olx(olx_stream_current_instruction_offset,
		   stream,
		   &origin);

	origin += base_address;

	disp = continuation - origin - sizeof(struct landing_pad);

	assert((disp >= ARCH_MAX_NEG_JMP_REL) &&
	       (disp <= ARCH_MAX_POS_JMP_REL));

	struct landing_pad pad = {
		.endbr64    = { 0xf3, 0x0f, 0x1e, 0xfa },
		.jmp_opcode = JMP32,
		.jmp_disp   = disp,
	};

	ensure_olx(olx_add_instruction, stream,
		   &pad, sizeof(pad));

	return origin;
}

static void add_jmp_to_continuation(olx_stream stream,
				    olx_stream trampoline_stream,
				    uptr base_address,
				    uptr continuation)
{
	u8 jmp_to_tramp[] = {
		/* jmp *DISP(%rip) */
		0xff, 0x25, -1, -1, -1, -1,
	};

	uptr to_trampoline;

	to_trampoline = push_landing_pad(trampoline_stream,
					 base_address,
					 continuation);

	ensure_olx(olx_add_instruction_referencing_data,
		   stream,
		   &jmp_to_tramp, sizeof(jmp_to_tramp),
		   2, OLX_ENCODE32,
		   &to_trampoline, sizeof(to_trampoline),
		   0);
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
	 * lea -128(%rsp), %rsp
	 * call DISP1
	 * lea -128(%rsp), %rsp
	 * push DUMMY
	 * lea -128(%rsp), %rsp
	 * push DISP2
	 * call *DISP3(%rip)
	 * ret $0x80
	 * goto_program_continuation:
	 * lea 136(%rsp), %rsp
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

	ensure_olx(olx_align_next_data, stream,
		   offsetof(struct probe_descriptor, align_label));

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &push_disp, sizeof(push_disp),
		   1, OLX_ENCODE32,
		   &olx_descriptor, sizeof(olx_descriptor),
		   -sizeof(call_mem_abs));

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &call_mem_abs, sizeof(call_mem_abs),
		   2, OLX_ENCODE32,
		   &ret_handler_addr, sizeof(ret_handler_addr),
		   0);

	ensure_olx(olx_add_instruction, stream,
		   &ret_80, sizeof(ret_80));

	ensure_olx(olx_add_instruction, stream,
		   &restore_redzone_and_caller,
		   sizeof(restore_redzone_and_caller));
}

struct relocation_closure {
	struct patch_struct *patch;
	olx_stream           trampoline_stream;
};

static uptr on_relative_relocation(uptr continuation,
				   void *raw_closure)
{
	struct relocation_closure *closure = raw_closure;

	return push_landing_pad(closure->trampoline_stream,
				closure->patch->trampoline.ex,
				continuation);
}

static void call_handler(const struct patch_struct *patch,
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

	switch (patch->exec_model.type) {
	case PATCH_EXEC_MODEL_PROBE:              /* fall through */
	case PATCH_EXEC_MODEL_PROBE_AROUND:       /* fall throught */
	case PATCH_EXEC_MODEL_PROBE_AROUND_STEP:
		handler_address = cast(uptr, &generic_handler);
		break;
	case PATCH_EXEC_MODEL_PROBE_RETURN:
		handler_address = cast(uptr, &ret_handler);
		break;
	default:
		panic("execution model not implemented");
	}

	ensure_olx(olx_add_instruction, stream,
		   &save_redzone, sizeof(save_redzone));

	ensure_olx(olx_align_next_data, stream,
		   offsetof(struct probe_descriptor, align_label));

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &push_disp, sizeof(push_disp),
		   1, OLX_ENCODE32,
		   pdesc, sizeof(*pdesc),
		   -sizeof(call_mem_abs));

	ensure_olx(olx_stream_current_data_offset, stream,
		   ret_address);

	*ret_address -= sizeof(uptr);

	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &call_mem_abs, sizeof(call_mem_abs),
		   2, OLX_ENCODE32,
		   &handler_address, sizeof(handler_address),
		   0);
}

static void make_patch_olx(struct patch_struct *patch,
			   olx_stream trampoline_stream)
{
	olx_stream stream;
	u16 *offsets;
	enum patch_exec_model_type exec_type;
	size_t insns_cnt;
	struct relocation_closure closure = {
		.patch             = patch,
		.trampoline_stream = trampoline_stream,
	};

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

	insns_cnt = patch->region_insns_cnt;
	offsets   = &patch->arch.olx_offsets[0];

	ensure_olx(olx_make, &stream);

	/*
	 * We are coming from an absolute jump in trampoline.  endbr64 is
	 * requird for CFE support.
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
	call_handler(patch, &pdesc, stream, &ret_address);

	/*
	 * Shadow stack, from CFE, needs to be rebalance because the handler has
	 * mutate the stack directly.
	 */
	if (PATCH_EXEC_MODEL_PROBE_RETURN == exec_type) {
		rebalance_shadow_stack(stream, &pdesc, &ret_offset);
	}

	/*
	 * Always add the first instruction.
	 */
	{
		u64 offset;

		ensure_olx(olx_stream_current_instruction_offset, stream,
			   &offset);
		offsets[0] = offset;

		ensure_olx(olx_add_instruction_and_relocate,
			   stream,
			   patch_insn_bytes(patch, 0),
			   patch_insn_size(patch, 0),
			   patch_insn_addr(patch, 0),
			   on_relative_relocation,
			   &closure);
	}

	if (PATCH_EXEC_MODEL_PROBE_AROUND_STEP == exec_type) {

		uptr pc;

		if (insns_cnt == 1) {
			pc = patch_end(patch);
		} else {
			pc = patch_insn_addr(patch, 1);
		}

		add_call_to_generic_handler(stream, &pdesc, pc);
	}

	for (size_t k=1; k<insns_cnt; ++k) {

		u64 offset;

		ensure_olx(olx_stream_current_instruction_offset, stream,
			   &offset);

		offsets[k] = offset;

		ensure_olx(olx_add_instruction_and_relocate,
			   stream,
			   patch_insn_bytes(patch, k),
			   patch_insn_size(patch, k),
			   patch_insn_addr(patch, k),
			   on_relative_relocation,
			   &closure);
	}

	switch (exec_type){
	case PATCH_EXEC_MODEL_PROBE_AROUND:
		add_call_to_generic_handler(stream, &pdesc, patch_end(patch));
		/* fall through */
	default:
		add_jmp_to_continuation(stream, trampoline_stream,
					patch->trampoline.ex,
					patch_end(patch));
		break;
	}

	u64 total_instruction_byte;

	ensure_olx(olx_stream_current_instruction_offset, stream,
		   &total_instruction_byte);

	ensure_olx(olx_flush, stream, make_olx_buffer, NULL,
		   &patch->olx_addr,
		   &patch->olx_size);

	if (PATCH_EXEC_MODEL_PROBE_RETURN == exec_type) {
		ret_address += patch->olx_addr + total_instruction_byte;
		ret_offset  += patch->olx_addr;
		*cast(uptr *, ret_address) = ret_offset;
	}

	ensure_olx(olx_drop, stream);
}

static void *move_to_trampoline(size_t *size, void *trampoline)
{
	(void) size;
	return trampoline;
}

static void connect_patch_flow(struct patch_struct *patch)
{
	u8 jmp_olx[] = {
		0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
	};

	uptr continuation = 0;
	olx_stream stream;

	ensure_olx(olx_make, &stream);

	/* Jump to OLX: jmp *DISP(%rip) */
	ensure_olx(olx_add_instruction_referencing_data, stream,
		   &jmp_olx, sizeof(jmp_olx),
		   2, OLX_ENCODE32,
		   &continuation, sizeof(continuation),
		   0);

	/* This add landing pads. */
	make_patch_olx(patch, stream);

	/* Add padding in instruction to align data. */
	size_t pre_padding;
	size_t total_instruction_byte;
	size_t total_data_byte;
	size_t post_padding;

	pre_padding = patch->trampoline.ex % instruction_cache_line_size;

	ensure_olx(olx_stream_current_instruction_offset,
		   stream,
		   &total_instruction_byte);

	ensure_olx(olx_stream_current_data_offset,
		   stream,
		   &total_data_byte);

	assert(total_instruction_byte + total_data_byte <=
	       patch_trampoline_size(patch));

	post_padding = (instruction_cache_line_size -
			pre_padding -
			total_instruction_byte -
			total_data_byte);

	/* Ensure no underflow! */
	assert((pre_padding + total_instruction_byte + total_data_byte) <=
	       instruction_cache_line_size);

	{
		u8 padding[post_padding];

		memset(&padding, 0xcc, sizeof(padding));

		ensure_olx(olx_add_instruction, stream,
			   &padding, sizeof(padding));
	}

	/* Flush trampoline stream */
	size_t total_size;

	ensure_olx(olx_flush, stream,
		   move_to_trampoline,
		   cast(void *, patch->trampoline.wr),
		   NULL, &total_size);

	ensure_olx(olx_drop, stream);

	assert(total_size + pre_padding == instruction_cache_line_size);

	/* Store address of OLX. */
	*cast(uptr*, patch->trampoline.wr + total_size - sizeof(uptr)) = patch->olx_addr;
}

static void compute_patch_window(struct patch_struct *patch, size_t nop_pad,
				 size_t *trampoline_size)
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

	*trampoline_size = patch_trampoline_size(patch);
}

static bool try_fit(struct patch_struct *patch, size_t trampoline_size)
{
	struct jmp_pattern pattern;
	bool ret;

	ret = false;

	if ((1 != patch->region_insns_cnt) ||
	    (patch_size(patch) < CALL_INSN_SIZE)) {
		goto out;
	}

	/* jmp *DISP(%rip) + ADDRES + 1|2 landing pad. */
	assert(trampoline_size == TRAMPOLINE_ENTRY_SIZE + LANDING_PAD_SIZE ||
	       trampoline_size == TRAMPOLINE_ENTRY_SIZE + 2 * LANDING_PAD_SIZE);

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	ret = try_acquire_trampoline(patch, &pattern, 0, trampoline_size);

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

static bool do_try_nop_jmp_fit(struct patch_struct *patch,
			       size_t trampoline_size)
{
	struct jmp_pattern pattern;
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

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	ret = try_acquire_trampoline(patch, &pattern, 0,
				     trampoline_size);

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
		   CALL_INSN_SIZE);

	/* Skip bytes from instruction */
	jmp_off >>= (CALL_INSN_SIZE - 1) - hole_size;

	memcpy(cast(void*, wxe_hole.wr), cast(void*, &jmp_off), hole_size);
out:
	return ret;
}

static bool try_nop_jmp_fit(struct patch_struct *patch, size_t trampoline_size)
{
	/*
	 * Only do this algorithm if the patch origin is at the last
	 * instruction.
	 */
	if (1 != patch->region_insns_cnt ||
	    patch->dfunc_insn_offset != patch->dfunc->insns_cnt - 1) {
		return false;
	}

	return do_try_nop_jmp_fit(patch, trampoline_size);
}

static bool try_nop_jmp(struct patch_struct *patch, size_t trampoline_size)
{
	bool success;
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
	success = dwarf_acquire_hole(target, CALL_INSN_SIZE, &nop_begin, &nop_size);

	if (success){
		goto found_hole;
	}

	/* Punning */
	for (size_t i=0; i<array_size(fix_bytes); ++i) {
		off     = cast(s8, fix_bytes[i]);
		target  = base + off;
		success = dwarf_acquire_hole(target, CALL_INSN_SIZE,
					     &nop_begin, &nop_size);
		if (success) {
			goto found_hole;
		}
	}

	success = false;

	goto out;
fit:
	for (off=-128; off<128; ++off) {
		target  = base + off;
		success = dwarf_acquire_hole(target, CALL_INSN_SIZE,
					     &nop_begin, &nop_size);
		if (success) {
			goto found_hole;
		}
	}

	success = false;

	goto out;

found_hole:

	for (size_t i=0; i<ARCH_JMP_PATTERN_BYTE_CNT; ++i) {
		pattern.bytes[i].type = PATTERN_ANY;
	}

	assert(instruction_cache_line_size >= trampoline_size);

	success = acquire_trampoline(instruction_cache_line_size -
				     trampoline_size,
				     cast(void*, target + CALL_INSN_SIZE),
				     &pattern,
				     &patch->trampoline.wr,
				     &patch->trampoline.ex);

	if (!success) {
		dwarf_release_hole(nop_begin, nop_size);
		goto out;
	}

	big_off = patch->trampoline.ex - target - CALL_INSN_SIZE;

	wxe_addresses_pair(&tgt_addr, target);

	memset(cast(void*, tgt_addr.wr - (target - nop_begin)),
	       INT3, target - nop_begin);

	store_jmp(cast(uptr, tgt_addr.wr));
	memcpy(cast(void*, tgt_addr.wr + 1), &big_off, sizeof(big_off));

	patch->arch.algo      = ARCH_ALGO_NOP_JMP;
	patch->arch.nop_pad   = 0;
	patch->arch.nop_off   = off;
	patch->arch.nop_begin = nop_begin;
	patch->arch.nop_size  = nop_size;
	patch->region_insns_cnt = region_insns_cnt;
out:
	return success;
}

static bool do_try_alias(struct patch_struct *patch, size_t padding)
{
	bool success;
	struct jmp_pattern pattern;
	size_t k;
	size_t trampoline_size;

	success = false;

	compute_patch_window(patch, padding, &trampoline_size);

	if (patch_size(patch) - padding < CALL_INSN_SIZE) {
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
			pattern.bytes[k].any_of[0] = insn->bytes[j];
			++k;

			if (k == ARCH_JMP_PATTERN_BYTE_CNT) {
				goto good_pattern;
			}
		}
	}

	goto bad_pattern;

good_pattern:
	success = try_acquire_trampoline(patch, &pattern, padding,
					 trampoline_size);

	if (success) {
		patch->arch.algo    = ARCH_ALGO_ALIAS;
		patch->arch.nop_pad = padding;
	}

bad_pattern:
out:
	return success;
}

static bool do_try_punning(struct patch_struct *patch, size_t padding)
{
	struct jmp_pattern pattern;
	bool success;
	size_t k;
	size_t trampoline_size;

	success = false;

	compute_patch_window(patch, padding, &trampoline_size);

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

	for (size_t i=1; i<patch->region_insns_cnt && k < ARCH_JMP_PATTERN_BYTE_CNT; ++i) {

		const struct insn *insn;

		insn = patch_insn(patch, i);

		if (k == ARCH_JMP_PATTERN_BYTE_CNT) {
			break;
		}

		/* Head is fix for first byte of each instruction. */
		pattern.bytes[k].type = PATTERN_FIX;

		static_assert(sizeof(pattern.bytes[k].any_of) >=
			      sizeof(fix_bytes),
			      "Overflow");

		memcpy(pattern.bytes[k].any_of,
		       fix_bytes,
		       sizeof(fix_bytes));

		pattern.bytes[k].bytes_cnt = array_size(fix_bytes);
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

	success = try_acquire_trampoline(patch, &pattern, padding,
					 trampoline_size);

	if (success) {
		patch->arch.algo    = ARCH_ALGO_PUNNING;
		patch->arch.nop_pad = padding;
	}
out:
	return success;
}

static bool try_alias(struct patch_struct *patch)
{
	if (patch_size(patch) < CALL_INSN_SIZE) {
		return false;
	}

	for (size_t padding=0; padding<patch_insn_size(patch, 0); ++padding) {
		if (do_try_alias(patch, padding)) {
			return true;
		}
	}

	return false;
}
static bool try_punning(struct patch_struct *patch)
{
	for (size_t padding=0; padding<patch_insn_size(patch, 0); ++padding) {
		if (do_try_punning(patch, padding)) {
			return true;
		}
	}

	return false;
}

static bool try_trap(struct patch_struct *patch)
{
	size_t trampoline_size;

	patch->region_insns_cnt = 1;
	patch->arch.algo        = ARCH_ALGO_TRAP;

	trampoline_size = patch_trampoline_size(patch);

	assert(instruction_cache_line_size >= trampoline_size);

	return acquire_any_trampoline(instruction_cache_line_size - trampoline_size,
				      cast(void*, patch_origin(patch)),
				      &patch->trampoline.wr, &patch->trampoline.ex);
}

static bool do_make_patch_arch(struct patch_struct *patch,
			       size_t trampoline_size,
			       u64 flags)
{
	if (patch_insn_size(patch, 0) >= JMP_INSN_SIZE) {
		return try_fit(patch, trampoline_size);
	}

	return (try_nop_jmp_fit(patch, trampoline_size) ||
		try_nop_jmp(patch, trampoline_size) ||
		try_alias(patch) ||
		try_punning(patch) ||
		((PATCH_MAKE_ALLOW_TRAP & flags) && try_trap(patch)));
}

static bool check_head(const struct patch_struct *patch)
{
	return is_insn_patchable(patch_insn(patch, 0));
}

static void ensure_correctness(struct patch_struct *patch)
{
	for (size_t k=0; k<patch->region_insns_cnt; ++k) {
		if (!is_insn_patchable(patch_insn(patch, k))) {
			panic("patch include none patchable instruction");
		}
	}
}

#define MIN_CFA_OFFSET 0x00
#define MAX_CFA_OFFSET 0xff

patch_status make_patch_arch(struct patch_struct *patch, u64 flags)
{
	patch_status ret = PATCH_BUG;
	bool success;
	size_t trampoline_size;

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

	compute_patch_window(patch, 0, &trampoline_size);

	success = do_make_patch_arch(patch, trampoline_size, flags);

	if (success) {
		ensure_correctness(patch);

		connect_patch_flow(patch);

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
	case ARCH_ALGO_NOP_JMP:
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
	case ARCH_ALGO_NOP_JMP:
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
	case ARCH_ALGO_NOP_JMP:
		return "nop-jump";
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
