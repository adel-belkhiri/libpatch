/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_INTERNAL_ARCH_H
#define LIBPATCH_INTERNAL_ARCH_H

#ifndef __ASSEMBLER__

#  define ARCH_THREADS_SYNC (1 << 0)
#  define ARCH_CORES_SYNC   (1 << 1)

enum patch_arch_algo {
	ARCH_ALGO_FIT = 1,
};

struct patch_struct_arch {
	int flags;
	enum patch_arch_algo algo;
};

/*
 * Worst case scenario is four 1 byte instructions followed by a 15 bytes
 * instruction.
 */
#  define MAX_REGION_INSN 5
#  define MAX_REGION_SIZE 19

#  define DISASSEMBLER_ARCH CS_ARCH_X86
#  define DISASSEMBLER_MODE CS_MODE_64

#  define CALL_INSN_SIZE 5
#  define JMP_INSN_SIZE  5
#  define ABS_JMP_SIZE   6
/* rax, rax, movabs, mov, pop, ABS_JMP */
#  define ABS_CALL_SIZE (1 + 1 + 10 + 5 + 1 + ABS_JMP_SIZE)

extern void make_olx(cs_insn *insns, size_t insns_cnt, struct olx_entry *entry);
extern void drop_all_olx_buffers(void);

#endif	/* ! __ASSEMBLER__ */

#define GENERIC_TRAMPOLINE_SIZE_ARCH 14

#endif
