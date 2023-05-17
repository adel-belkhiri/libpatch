/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <string.h>

#include <libpatch/patch.h>

#include "arch/internal.h"
#include "arch/dynamic.h"
#include "core/last-error.h"
#include "core/log.h"
#include "core/trampoline.h"
#include "sys/membarrier.h"

static patch_status init_membarriers(void)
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

	if (err < 0) {
		return push_error(PATCH_ERR_SYS,
				  "membarrier query error",
				  "#:error %s",
				  strerror(errno));
	}

	if ((err & requirements) != requirements) {
		return push_error(PATCH_ERR_SYS,
				  "missing requirements for membarrier",
				  "#:requirements %d #:features %d",
				  requirements, err);
	}

	for (size_t i=0; i<array_size(commands); ++i) {

		err = membarrier(commands[i], 0, 0);

		if (err < 0) {
			return push_error(PATCH_ERR_SYS,
					  "membarrier command error",
					  "#:command %d #:error %s",
					  commands[i], strerror(errno));
		}
	}

	return PATCH_OK;
}

static void fini_membarriers(void)
{
	/* Can't unregister membarrier expedited */
}

static patch_status init_sigtrap(void)
{
	int signals[] = {
		SIGTRAP,
		SIGILL,
	};
	sigset_t sa_mask;

	sigfillset(&sa_mask);

	for (size_t i=0; i<array_size(signals); ++i) {

		struct sigaction act;

		act.sa_sigaction = on_trap;
		act.sa_flags     = SA_SIGINFO;
		act.sa_mask      = sa_mask;

		if (0 != sigaction(signals[i], &act, NULL)) {

			int saved_errno = errno;

			act.sa_flags = 0;
			act.sa_handler = SIG_DFL;

			for (size_t k=0; k<i; ++k) {
				sigaction(signals[k], &act, NULL);
			}

			return push_error(PATCH_ERR_SYS,
					  "failed to set signal handler",
					  "#:signal %d #:error %s",
					  signals[i], strerror(saved_errno));
		}
	}

	return PATCH_OK;
}

static void fini_sigtrap(void)
{
	struct sigaction act;
	int signals[] = {
		SIGTRAP,
		SIGILL,
	};

	act.sa_flags = 0;
	act.sa_handler = SIG_DFL;

	for (size_t k=0; k<array_size(signals); ++k) {
		sigaction(signals[k], &act, NULL);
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

static patch_status init_xstates(void)
{
	u32 xsave_bitmap_hi, xsave_bitmap_lo;
	u32 features;
	patch_status ret;

	cpuid(1, 0,
	      NULL,
	      NULL,
	      &features,
	      NULL);

	if (CPUID_XSAVE_FEATURE != (features & CPUID_XSAVE_FEATURE)) {
		ret = push_error(PATCH_ERR_SYS,
				 "processor does not support instruction XSAVE",
				 "#:features %" PRIu32,
				 features);
		goto out;

	} else {
		ret = PATCH_OK;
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
out:
	return ret;
}

__public
patch_status patch_x86_64_state_component(void *extended_states, uint8_t i,
					  void **state, size_t *size)
{
	patch_status ret = PATCH_BUG;

	if (i < 2) {
		*state = extended_states;
		*size  = 512;
		ret    = PATCH_OK;
		goto out;
	}

	if (unlikely(i >= 64)) {
		ret = push_error(PATCH_ERR_INVAL,
				 "state component out of bound",
				 "#:bound [0, 64) #:component %" PRIu8,
				 i);
		goto out;
	}

	if (0 == (xsave_bitmap & (1 << i))) {
		ret = push_error(PATCH_ERR_NOT_SUP,
				 "component not supported",
				 "#:component %" PRIu8,
				 i);
		goto out;
	}

	if (unlikely(0 == xstate_components[i].offset)) {
		ret = push_error(PATCH_ERR_NOT_SUP,
				 "component is a supervisor state",
				 "#:component %" PRIu8,
				 i);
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

patch_status patch_init_arch(const struct patch_option *opts, size_t opts_cnt)
{
	patch_status ret = PATCH_BUG;

	ret = init_xstates();

	if (PATCH_OK != ret) {
		goto out;
	}

	for (size_t i=0; i<opts_cnt; ++i) {
		switch (opts[i].type) {
		default:
			break;
		}
	}

	ret = init_sigtrap();

	if (PATCH_OK != ret) {
		goto fail_sigtrap;
	}

	ret = init_membarriers();

	if (PATCH_OK != ret) {
		goto fail_membarriers;
	}

	set_trampoline_handler(HANDLER_GENERIC, cast(uptr, &generic_handler));
	set_trampoline_handler(HANDLER_RET, cast(uptr, &ret_handler));

	goto out;

fail_membarriers:
	fini_sigtrap();
fail_sigtrap:
out:
	return ret;
}

void patch_fini_arch(void)
{
	fini_membarriers();
	fini_sigtrap();
}
