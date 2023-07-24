/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include <errno.h>
#include <signal.h>

#include <urcu/urcu-bp.h>

#include "arch/internal.h"
#include "core/dynamic.h"
#include "core/patch.h"

/*
 * This is the slow path of a probe.  A thread can execute this signal handler
 * for the following reasons:
 *
 *  1) A patch was installed and the choosen algorithm is the punning algorithm
 *  where trap/illegal bytes were used in the patch region on instructions that
 *  are basic blocks entry.
 *
 *  2) The thread executes the patch region while it's been modified.
 *
 *  The handler check if a patch exists at the trap location under RCU
 *  protection.  If so, then the corresponding OLX address is found and the
 *  thread is resume at that location.  Otherwise, the thread is moved to the
 *  address of the instruction that trapped for retry.
 */
void on_trap(int sig, siginfo_t *info, void *ucontext)
{
	(void) sig;
	(void) info;

 	struct patch_struct *patch;
	mcontext_t *mctx;
	uptr rip;

	mctx = &cast(ucontext_t*, ucontext)->uc_mcontext;
	rip  = cast(uptr, mctx->gregs[REG_RIP]);

	/*
	 * NOTE: int3 is a valid instruction as opposed to the illegal ones that
	 * generate SIGILL.  Therefore, the instruction pointer is incremented
	 * after executing it while illegal instructions does not change the
	 * instruction pointer.
	 */
	if (SIGTRAP == sig) {
		rip -= 1;
	}

	/*
	 * Read RCU lock allows for finding the corresponing patch at
	 * instruction pointer location.  The reference returned, if not NULL,
	 * is valid as long as the lock is held.
	 */
	rcu_read_lock_bp(); {

		patch = find_patch(rip);

		/*
		 * If we don't find a patch, it means that by the time we've triggered
		 * the interrupt and we end up here, the patch has been uninstalled.
		 * The correct thing to do here is to simply return.
		 */
		if (patch) {

			/*
			 * If the instruction pointer is at the patch origin, then the
			 * thread must execute the full instrumentaiton and thus the it
			 * is moved to the begining of the patch trampoline.
			 *
			 * Otherwise, the corresponding OLX address is found.
			 */
			if (patch_origin(patch) == rip) {
				mctx->gregs[REG_RIP] = patch->trampoline.ex;
			} else {
				ssize_t olx_offset;
				uptr addr;

				addr = (cast(uptr, patch_origin(patch)) +
					patch_insn_size(patch, 0));

				olx_offset = -1;
				for (size_t i=1; i<patch->region_insns_cnt; ++i) {
					if (addr == rip) {
						olx_offset = patch->arch.olx_offsets[i];
						break;
					}
					addr += patch_insn_size(patch, i);
				}

				assert(olx_offset >= 0);
				assert(patch->olx_addr);

				mctx->gregs[REG_RIP] = patch->olx_addr + olx_offset;
			}
		} else {
			mctx->gregs[REG_RIP] = rip;
		}

	} rcu_read_unlock_bp();
}

__attribute__((target("general-regs-only")))
uptr dynamic_tp_entry_x86(struct trampoline_info *tinfo,
			  struct patch_exec_context *ctx)
{
	struct tls_infos *infos;
	int saved_errno;
	uptr ret;
	bool restore_extended_states;

	saved_errno = errno;

	restore_extended_states = false;

	if (tinfo) {

		bool xstates_clobbered = (tinfo->touch_extended_states &&
					  tinfo->clobber_extended_states);
		bool xstates_overwite = tinfo->write_extended_states;

		/*
		 * If the instrumenter will clobber the extended states and the
		 * function touch these states, it is necessary to save the
		 * states.
		 *
		 * Same if the instrumenter will write to the states.
		 *
		 * Otherwise, if the instrumenter only require to read the
		 * states, there is no need for restoring it.
		 */
		if (xstates_clobbered || xstates_overwite) {
			restore_extended_states = true;
			xsave(ctx->extended_states);
		} else if (tinfo->read_extended_states) {
			xsave(ctx->extended_states);
		}

		if (tinfo->has_post_probe) {

			infos = tls_infos;

			/*
			 * make_tls_infos() calls pthread_setspecific() which
			 * might clobber extended states.
			 */
			if (unlikely(!infos)) {
				if (tinfo->touch_extended_states &&
				    !restore_extended_states) {
					xsave(ctx->extended_states);
				}
				infos = tls_infos = make_tls_infos();
			}

			infos->post_info.restore_extended_states =
				restore_extended_states;

			ret = dynamic_tp_entry_pre_with_post(infos, tinfo, ctx);
		} else {
			ret = dynamic_tp_entry_pre(tinfo, ctx);
		}

		return ret;
	}

	infos = tls_infos;

	assert(infos);

	ret = dynamic_tp_entry_post(infos, ctx);

	if (infos->post_info.restore_extended_states) {
		xrestore(ctx->extended_states);
	}

	if (errno != saved_errno) {
		errno = saved_errno;
	}

	return ret;
}

__attribute__((target("general-regs-only")))
uptr dynamic_tp_fentry_x86(struct trampoline_info *tinfo,
			   struct patch_exec_context *ctx)
{
	struct tls_infos *infos;
	int saved_errno;
	uptr ret;

	saved_errno = errno;

	if (tinfo) {
		if (tinfo->read_extended_states) {
			xsave(ctx->extended_states);
		}
	}

	infos = get_tls_infos();

	ret = dynamic_tp_fentry(infos, tinfo, ctx);

	if (errno != saved_errno) {
		errno = saved_errno;
	}

	return ret;
}
