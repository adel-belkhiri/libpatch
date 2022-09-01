/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_BEGIN_ARCH_INTERNAL_H
#define LIBPATCH_BEGIN_ARCH_INTERNAL_H

#include <linux/membarrier.h>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>

enum handler_type {
	HANDLER_GENERIC,
	HANDLER_LEAF,
	HANDLER_FENTRY,
};

enum patch_arch_algo {
	ARCH_ALGO_FIT = 1,
	ARCH_ALGO_PUNNING,
	ARCH_ALGO_ALIAS,
	ARCH_ALGO_NOP_JMP,
	ARCH_ALGO_NOP_JMP_FIT,
};

struct patch_struct_arch {
	enum patch_arch_algo algo;
	u8                   nop_pad;
	s8                   nop_off;
	uptr                 nop_begin;
	size_t               nop_size;
};

struct olx_entry {
	uptr begin;
	u16  qword_cnt;
};

struct patch_struct;

extern u8 trap_byte;
extern int tap_sig;

static inline int membarrier(int cmd, unsigned int flags, int cpu_id)
{
	return syscall(SYS_membarrier, cmd, flags, cpu_id);
}

extern void make_olx(bool redzone_skipped, cs_insn *insns, size_t insns_cnt, uptr k, u16 *offsets, struct olx_entry *entry);
extern void drop_all_olx_buffers(void);
extern void drop_olx(void *ptr, size_t size);

extern void fentry_handler(void);
extern void fentry_post_handler(void);

extern void generic_handler(void);
extern void generic_post_handler(void);

extern void leaf_handler(void);
extern void leaf_post_handler(void);

extern void on_trap(int sig, siginfo_t *info, void *ucontext);


#endif
