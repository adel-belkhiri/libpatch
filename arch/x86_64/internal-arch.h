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

#endif	/* ! __ASSEMBLER__ */

#define GENERIC_TRAMPOLINE_SIZE_ARCH 14

#endif
