/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_X86_64_PATCH_H
#define LIBPATCH_X86_64_PATCH_H

#include "arch/const.h"

enum patch_arch_algo {
	ARCH_ALGO_NONE = 0,
	ARCH_ALGO_FIT,
	ARCH_ALGO_PUNNING,
	ARCH_ALGO_ALIAS,
	ARCH_ALGO_NOP_JMP_ALIAS,
	ARCH_ALGO_NOP_JMP_PUNNING,
	ARCH_ALGO_NOP_JMP_FIT,
	ARCH_ALGO_TRAP,
};

struct patch_struct_arch {
	enum patch_arch_algo algo;
	u8                   nop_pad;
	s8                   nop_off;
	uptr                 nop_begin;
	size_t               nop_size;
	u16                  olx_offsets[ARCH_MAX_REGION_INSN];
	u8                   region[ARCH_MAX_REGION_SIZE];
};

#endif /* LIBPATCH_X86_64_PATCH_H */
