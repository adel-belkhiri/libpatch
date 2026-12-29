/*
 * SPDX-License-Identifier: LGPL-2.1-only
 */

#ifndef LIBPATCH_X86_64_SYNC_H
#define LIBPATCH_X86_64_SYNC_H

#include "core/common.h"
#include "common/membarrier.h"

/*
 * Make every running thread of the process execute a serializing instruction, so
 * that they all see the code written before.
 */
static inline void sync_cores(void)
{
	if (unlikely(membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED_SYNC_CORE, 0, 0) < 0)) {
		panic("sync_cores() - %m");
	}
}

#endif /* LIBPATCH_X86_64_SYNC_H */
