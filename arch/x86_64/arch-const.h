/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_ARCH_CONST_H
#define LIBPATCH_ARCH_CONST_H

/*
 * Worst case scenario is four 1 byte instructions followed by a 15 bytes
 * instruction.
 */
#define MAX_REGION_INSN 5
#define MAX_REGION_SIZE 19

#define DISASSEMBLER_ARCH CS_ARCH_X86
#define DISASSEMBLER_MODE CS_MODE_64

#define CALL_INSN_SIZE 5u
#define JMP_INSN_SIZE  5u
#define ABS_JMP_SIZE   6u
#define ABS_CALL_SIZE  6u

#define ARCH_JMP_PATTERN_BYTE_CNT 4

#define MAX_NEG_JMP_REL -2147483648 /* -2^31     */
#define MAX_POS_JMP_REL  2147483647 /*  2^31 - 1 */

#endif
