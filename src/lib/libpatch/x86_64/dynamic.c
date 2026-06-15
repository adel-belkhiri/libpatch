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
cattr_public
void libpatch_on_trap(int sig, siginfo_t *info, void *ucontext)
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
				struct patch_olx_snapshot *snap;
				ssize_t olx_offset;

				/*
				 * Consume the published OLX mapping snapshot
				 * instead of patch->olx_addr / arch.olx_offsets
				 * directly: an overlap rebuild mutates those in
				 * place and could be observed torn here.  The
				 * acquire load pairs with the release store in
				 * publish_olx_snapshot().
				 */
				snap = __atomic_load_n(&patch->olx_snapshot,
						       __ATOMIC_ACQUIRE);
				if (!snap || snap->olx_addr == 0) {
					mctx->gregs[REG_RIP] = rip;
					goto out;
				}

				olx_offset = -1;
				for (size_t i=1; i<snap->region_insns_cnt; ++i) {
					if (snap->region_addrs[i] == rip) {
						/*
						 * Enter at entry_offsets[i], not
						 * olx_offsets[i]: when this instruction
						 * carries an overlap child the former
						 * points at the child's pre-handler, so a
						 * thread that reached the relocated basic
						 * block by branching (and trapped on its
						 * punned original) still runs the probe
						 * before the instruction.  With no child
						 * the two offsets are identical.
						 */
						olx_offset = snap->entry_offsets[i];
						break;
					}
				}

				if (olx_offset < 0) {
					mctx->gregs[REG_RIP] = rip;
					goto out;
				}

				mctx->gregs[REG_RIP] = snap->olx_addr + olx_offset;
			}
		} else {
			mctx->gregs[REG_RIP] = rip;
		}

out:
	} rcu_read_unlock_bp();
}

void dynamic_handler_C(struct patch_exec_context *ctx,
		       struct probe_descriptor *pd,
		       uptr real_pc)
{
	ctx->user_data = pd->user_data;
	ctx->program_counter = real_pc;
	pd->procedure(ctx, 1);
}
