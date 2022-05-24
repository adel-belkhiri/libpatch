/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <linux/membarrier.h>
#include <linux/version.h>

#include <urcu/urcu-bp.h>

#include "core/internal.h"
#include "mem/alloc.h"
#include "utils/buf.h"
#include "utils/page.h"

/* int3 by default */
static u8 trap_byte = 0xcc;
static int trap_sig = SIGTRAP;

int membarrier(int cmd, unsigned int flags, int cpu_id)
{
	return syscall(SYS_membarrier, cmd, flags, cpu_id);
}

static void store_byte(uptr at, u8 byte)
{
	memcpy(cast(void*, at), &byte, sizeof(u8));
}

static void store_trap(struct patch_struct *patch)
{
	store_byte(patch->orig_insns[0].address, trap_byte);
}

static void store_jmp(struct patch_struct *patch)
{
	store_byte(patch->orig_insns[0].address, 0xe8);
}

static bool can_reach(struct patch_struct *patch, void *target)
{
       uptr origin = patch->orig_insns[0].address;
       void *next  = cast(void*, origin + CALL_INSN_SIZE);

       ptrdiff_t jmp_tgt = target - next;

       return !(jmp_tgt < -4294967296 || jmp_tgt > 4294967295);
}

static void replace_body(struct patch_struct *patch)
{
	uptr origin = patch->orig_insns[0].address;
	void *next  = cast(void*, origin + CALL_INSN_SIZE);
	void* tgt   = cast(void*, patch->trampoline);

	s32 jmp_tgt = tgt - next;

	assert(can_reach(patch, tgt));

	memcpy(cast(void*, origin + 1),
	       &jmp_tgt,
	       sizeof(jmp_tgt));

	/* Fill the rest with int3 so we can correcty disassemble again. */
	memset(cast(void*, origin + 1 + sizeof(jmp_tgt)),
	       0xcc, patch->orig_insns[0].size - CALL_INSN_SIZE);
}

static void restore_body(struct patch_struct *patch)
{
	memcpy(cast(void*, patch->orig_insns[0].address + 1),
	       &patch->orig_insns[0].bytes[1],
	       patch->orig_insns[0].size - 1);

	for (size_t i=1; i<patch->orig_insns_count; ++i) {
		memcpy(cast(void*, patch->orig_insns[i].address),
		       &patch->orig_insns[i].bytes,
		       patch->orig_insns[i].size);
	}
}

static void restore_head(struct patch_struct *patch)
{
	memcpy(cast(void*, patch->orig_insns[0].address),
	       &patch->orig_insns[0].bytes[0], 1);
}

static bool init_membarriers(void)
{
	int commands[] = {
		MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED_SYNC_CORE,
		MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED_RSEQ,
	};

	int requirements;
	int err;

	requirements = 0;

	for (size_t i=0; i<array_size(commands); ++i) {
		requirements |= commands[i];
	}

	err = membarrier(MEMBARRIER_CMD_QUERY, 0, 0);

	if (err < 0 ) {
		err_push("membarrier(QUERY): %m");
		return false;
	}

	if ((err & requirements) != requirements) {
		err_push("membarrier(QUERY): Missing requirements:  "
			 "Got %d expected %d",
			 err, requirements);
		return false;
	}

	for (size_t i=0; i<array_size(commands); ++i) {
		err = membarrier(commands[i], 0, 0);

		if (err < 0) {
			err_push("membarrier(%d): %m", commands[i]);
			return false;
		}
	}

	return true;
}

static void fini_membarriers(void)
{
	/* Can't unregister membarrier expedited */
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

static void on_trap(int sig, siginfo_t *info, void *ucontext)
{
	(void)sig;
	(void)info;

	mcontext_t *mctx;
	uptr rip, next;

	mctx = &cast(ucontext_t*, ucontext)->uc_mcontext;

	rip  = cast(uptr, mctx->gregs[REG_RIP]);
	next = rip + CALL_INSN_SIZE;

	rcu_read_lock_bp();

	/*
	 * If we don't find a patch, it means that by the time we've triggered
	 * the interrupt and we end up here, the tracepoint has been removed.
	 * The cororect thing to do here is to simply return.
	 */
	if (likely(find_patch(rip, NULL))) {
		mctx->gregs[REG_RIP] = cast(greg_t, &generic_handler);
		mctx->gregs[REG_RSP] -= 8;
		memcpy(cast(void*, mctx->gregs[REG_RSP]), &next, sizeof(next));
	}

	rcu_read_unlock_bp();
}

static bool init_sigtrap(void)
{
	struct sigaction act;
	int err;

	act.sa_sigaction = on_trap;
	act.sa_flags     = SA_SIGINFO;

	err = sigaction(trap_sig, &act, NULL);

	if (0 != err) {
		err_push("sigaction(%d): %m", trap_sig);
	}

	return 0 == err;
}

static void fini_sigtrap(void)
{
	struct sigaction act;

	act.sa_flags = 0;
	act.sa_handler = SIG_DFL;

	sigaction(trap_sig, &act, NULL);
}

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

	buf_for_each(it, patches_list) {

		patch = *it;

		switch (patch->arch.algo) {
		case ARCH_ALGO_FIT:
			restore_head(patch);
			break;
		}
	}

	/* Signal to everyone that we're about to reclaim memory. */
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
		olx_k               = cast(uptr, &generic_post_handler);
		patch->post_probe_k = insn->address + insn->size;
	} else {
		olx_k = insn->address + insn->size;
	}

	make_olx(&tp->insns[tp->func_off],
		 patch->orig_insns_count,
		 olx_k,
		 &patch->olx_entry);

	return PATCH_OK;
}

static uptr generic_trampoline = 0;

static patch_err do_make_patch_arch(const struct patch_tp *tp,
				    struct patch_struct *patch)
{
	patch_err ret;
	cs_insn *insn;
	u8 endbr64[] = { 0xf3, 0x0f, 0x1e, 0xfa };

	insn = &tp->insns[tp->func_off];

	if ((insn->size == sizeof(endbr64) )&&
	    (0 == memcmp(tp->insns[tp->func_off].bytes, endbr64, sizeof(endbr64)))) {
		ret = PATCH_EFAIL;
	} else if (tp->insns[tp->func_off].size >= CALL_INSN_SIZE) {
		ret = patch_fit_insn(tp, patch);
	} else {
		err_pushf("do_make_patch_arch %s", tp->insns[tp->func_off].mnemonic);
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

		if (can_reach(patch, cast(void*, generic_trampoline))) {
			patch->trampoline_region       = generic_trampoline;
			patch->trampoline_entry_offset = 0;
		} else {
			err_push("No reachable trampoline");
			ret = PATCH_EFAIL;
		}

		/*
		 * Acquire trampoline that must be aligned on cache boundary to
		 * avoid false sharing.
		 */
		ret = acquire_trampoline(cast(void*, tp->addr),
					 &pattern,
					 total_size,
					 cache_l1_size,
					 &wr,
					 &patch->trampoline);

		/* TODO: Remove assertion */
		assert(PATCH_OK == ret);

		memcpy(cast(void*, wr), trampoline_text, sizeof(trampoline_text));
		memcpy(cast(void*, wr) + sizeof(trampoline_text), &info, sizeof(info));

	} else {
		err_push("All patching algorithms failed");
	}

	return ret;
}

int drop_patch_arch( struct patch_struct *patch)
{
	if (patch->olx_entry.size > 0) {
		fini_olx_entry(&patch->olx_entry);
	}

	return 0;
}

patch_err patch_init_arch(const patch_opt *opts, size_t opts_cnt)
{
	patch_err err;
	bool success;

	for (size_t i=0; i<opts_cnt; ++i) {
		switch (opts[i].what) {
		case PATCH_OPT_SIGILL_BOOLEAN:
			if (opts[i].boolean) {
				/*
				 * Illegal instruction in 64
				 * bits mode but also not
				 * valid in 32.
				 */
				trap_byte = 0x9a;
				trap_sig  = SIGILL;
			}
			break;
			break;
		default:
			break;
		}
	}

	err = PATCH_ESYS;

	success = init_sigtrap();

	if (!success) {
		goto fail_sigtrap;
	}

	success = init_membarriers();

	if (!success) {
		goto fail_membarriers;
	}

	err = PATCH_OK;

	goto out;

fail_membarriers:
	fini_sigtrap();
fail_sigtrap:
out:
	return err;
}

void patch_fini_arch(void)
{
	fini_membarriers();
	fini_sigtrap();
}

void add_generic_trampoline_arch(uptr at)
{
	store_abs_jump(at, cast(uptr, generic_handler));

	generic_trampoline = at;
}
