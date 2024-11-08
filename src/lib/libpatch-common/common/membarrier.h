/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_COMMON_MEMBARRIER_H
#define LIBPATCH_COMMON_MEMBARRIER_H

#if defined(__linux__)

#  include <linux/membarrier.h>
#  include <sys/syscall.h>
#  include <unistd.h>

static inline int membarrier(int cmd, unsigned int flags, int cpu_id)
{
	return syscall(SYS_membarrier, cmd, flags, cpu_id);
}

#endif	/* __linux__ */

#endif	/* LIBPATCH_COMMON_MEMBARRIER_H */
