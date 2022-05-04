/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_ARCH_INTERNAL_H
#define LIBPATCH_ARCH_INTERNAL_H

#include <linux/membarrier.h>
#include <sys/syscall.h>
#include <unistd.h>

#define X86_64_LEAF_FUNC (1 << 0)

enum handler_type {
	HANDLER_GENERIC,
	HANDLER_LEAF,
};

enum patch_arch_algo {
	ARCH_ALGO_FIT = 1,
};

struct patch_struct_arch {
	int flags;
	enum patch_arch_algo algo;
};

extern u8 trap_byte;
extern int tap_sig;

static inline int membarrier(int cmd, unsigned int flags, int cpu_id)
{
	return syscall(SYS_membarrier, cmd, flags, cpu_id);
}

extern void make_olx(u64 flags, cs_insn *insns, size_t insns_cnt, uptr k, struct olx_entry *entry);
extern void drop_all_olx_buffers(void);

extern void leaf_handler(void);
extern void leaf_post_handler(void);
extern void generic_handler(void);
extern void generic_post_handler(void);

#endif
