/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <errno.h>

#include <urcu/urcu-bp.h>

#include "core/internal.h"
#include "utils/buf.h"

/*
 * Slow path.
 */
void on_trap(int sig, siginfo_t *info, void *ucontext)
{
	(void)sig;
	(void)info;

 	struct patch_struct_ref *ref;
	mcontext_t *mctx;
	uptr rip;

	mctx = &cast(ucontext_t*, ucontext)->uc_mcontext;
	rip  = cast(uptr, mctx->gregs[REG_RIP]);

	if (SIGTRAP == sig) {
		rip -= 1;
	}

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
		} else {
			ssize_t olx_offset;
			uptr addr;

			addr = (cast(uptr, patch_origin(patch)) +
				patch->insn_sizes[0]);

			olx_offset = -1;
			for (size_t i=1; i<patch->region_insns_cnt; ++i) {
				if (addr == rip) {
					olx_offset = patch->olx_offsets[i];
					break;
				}
				addr += patch->insn_sizes[i];
			}

			assert(olx_offset >= 0);
			assert(patch->olx.begin);
			mctx->gregs[REG_RIP] = patch->olx.begin + olx_offset;
		}
	} else {
		mctx->gregs[REG_RIP] = rip;
	}

	rcu_read_unlock_bp();
}
