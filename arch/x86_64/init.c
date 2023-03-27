/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <signal.h>

#include "core/internal.h"

u8 trap_byte = 0xcc;
int trap_sig = SIGTRAP;

static bool init_membarriers(void)
{
	int commands[] = {
		MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED_SYNC_CORE,
	};

	int requirements;
	int err;

	requirements = 0;

	for (size_t i=0; i<array_size(commands); ++i) {
		requirements |= commands[i];
	}

	err = membarrier(MEMBARRIER_CMD_QUERY, 0, 0);

	if (err < 0 ) {
		tracef("membarrier(QUERY): %m");
		return false;
	}

	if ((err & requirements) != requirements) {
		tracef("membarrier(QUERY): Missing requirements:  "
		       "Got %d expected %d", err, requirements);
		return false;
	}

	for (size_t i=0; i<array_size(commands); ++i) {
		err = membarrier(commands[i], 0, 0);

		if (err < 0) {
			tracef("membarrier(%d): %m", commands[i]);
			return false;
		}
	}

	return true;
}

static void fini_membarriers(void)
{
	/* Can't unregister membarrier expedited */
}

static bool init_sigtrap(void)
{
	int err;
	sigset_t sa_mask;
	int signals[] = {
		trap_sig,
		SIGILL,
	};

	sigfillset(&sa_mask);

	for (size_t i=0; i<array_size(signals); ++i) {

		struct sigaction act;

		act.sa_sigaction = on_trap;
		act.sa_flags     = SA_SIGINFO;
		act.sa_mask      = sa_mask;

		err = sigaction(signals[i], &act, NULL);

		if (0 != err) {
			tracef("sigaction(%d): %m", trap_sig);
			break;
		}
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

static inline void cpuid(u32 in_eax, u32 in_ecx,
			 u32 *out_eax, u32 *out_ebx,
			 u32 *out_ecx, u32 *out_edx)
{
	register u32 eax asm ("eax") = in_eax;
	register u32 ebx asm ("ebx");
	register u32 ecx asm ("ecx") = in_ecx;;
	register u32 edx asm ("edx");

	asm volatile ("cpuid"
		      : "+r" (eax), "=r" (ebx), "+r" (ecx), "=r" (edx)
		      :
		      :);

	if (out_eax) {
		*out_eax = eax;
	}

	if (out_ebx) {
		*out_ebx = ebx;
	}

	if (out_ecx) {
		*out_ecx = ecx;
	}

	if (out_edx) {
		*out_edx = edx;
	}
}

struct xstate_component {
	u32  offset;
	u32  size;
};

#define CPUID_XSAVE_FEATURE (1 << 26)

u64 xsave_bitmap;
u32 xsave_max_size;

struct xstate_component xstate_components[64];

static patch_err init_xstates(void)
{
	u32 xsave_bitmap_hi, xsave_bitmap_lo;
	u32 features;
	patch_err ret;

	cpuid(1, 0,
	      NULL,
	      NULL,
	      &features,
	      NULL);

	if (CPUID_XSAVE_FEATURE != (features & CPUID_XSAVE_FEATURE)) {
		ret = PATCH_EFAIL;
		goto out;

	}

	cpuid(0xd, 0,
	      &xsave_bitmap_lo,
	      NULL,
	      &xsave_max_size,
	      &xsave_bitmap_hi);

	xsave_bitmap = ((cast(u64, xsave_bitmap_hi) << 32) |
			cast(u64, xsave_bitmap_lo));

	/* x87/SSE state is fixed. */
	for (size_t k=0; k<2; ++k) {
		xstate_components[k].offset = 0;
		xstate_components[k].size   = 512;
	}

	for (size_t k=2; k<array_size(xstate_components); ++k) {
		cpuid(0xd, k,
		      &xstate_components[k].size,
		      &xstate_components[k].offset,
		      NULL, NULL);

	}
	ret = PATCH_OK;
out:
	return ret;
}

__public
patch_err patch_x86_64_state_component(void *extended_states, uint8_t i,
				       void **state, size_t *size)
{
	patch_err ret = PATCH_BUG;

	if (i < 2) {
		*state = extended_states;
		*size  = 512;
		goto out;
	}

	if (unlikely(i >= 64)) {
		ret = PATCH_EINVAL;
		goto out;
	}

	if (0 == (xsave_bitmap & (1 << i))) {
		ret = PATCH_ENOTSUP;
		goto out;
	}

	if (unlikely(0 == xstate_components[i].offset)) {
		ret = PATCH_ENOTSUP;
		goto out;
	}

	*state = extended_states + xstate_components[i].offset;

	if (size) {
		*size = xstate_components[i].size;
	}

	ret = PATCH_OK;
out:
	return ret;
}

patch_err patch_init_arch(const patch_opt *opts, size_t opts_cnt)
{
	patch_err err;
	bool success;

	err = init_xstates();

	if (PATCH_OK != err) {
		goto out;
	}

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
