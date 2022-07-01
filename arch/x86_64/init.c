/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <signal.h>

#include <urcu/urcu-bp.h>

#include "core/internal.h"

/* int3 by default */
u8 trap_byte = 0xcc;
int trap_sig = SIGTRAP;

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

static void on_trap(int sig, siginfo_t *info, void *ucontext)
{
	(void)sig;
	(void)info;

	struct patch_struct *patch;
	struct olx_tls_buffers *local_olx;
	mcontext_t *mctx;
	uptr rip, next;

	mctx = &cast(ucontext_t*, ucontext)->uc_mcontext;

	rip  = cast(uptr, mctx->gregs[REG_RIP]);
	next = rip + CALL_INSN_SIZE;

	rcu_read_lock_bp();

	patch = find_patch(rip, NULL);

	/*
	 * If we don't find a patch, it means that by the time we've triggered
	 * the interrupt and we end up here, the tracepoint has been removed.
	 * The correct thing to do here is to simply return.
	 */
	if (patch) {

		if (patch_origin(patch) == rip) {
			mctx->gregs[REG_RIP] = patch->trampoline;

			/* Simulate call for non leaf functions or fentry. */
			if (!is_patch_leaf(patch) || is_patch_fentry(patch)) {
				mctx->gregs[REG_RSP] -= 8;
				memcpy(cast(void*, mctx->gregs[REG_RSP]),
				       &next, sizeof(next));
			}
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

			local_olx = get_tls_olx();

			assert(patch->olx_entry.begin);
			assert(patch->olx_entry.size);

			memcpy(local_olx->write_buf,
			       cast(void*, patch->olx_entry.begin),
			       patch->olx_entry.size);

			mctx->gregs[REG_RIP] = cast(uptr,
						    (local_olx->execute_buf +
						     olx_offset));
		}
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

	set_trampoline_handler(HANDLER_GENERIC, cast(uptr, &generic_handler));
	set_trampoline_handler(HANDLER_LEAF, cast(uptr, &leaf_handler));
	set_trampoline_handler(HANDLER_FENTRY, cast(uptr, &fentry_handler));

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
