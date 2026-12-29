/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022-2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_ARCH_CONST_H
#define LIBPATCH_ARCH_CONST_H

/*
 * Worst case scenario is four 1 byte instructions followed by a 15 bytes
 * instruction.
 */
#define ARCH_MAX_REGION_INSN 5
#define ARCH_MAX_REGION_SIZE 19

#define ARCH_MAX_INSN_SIZE 16

#define ARCH_DISASSEMBLER_ARCH CS_ARCH_X86
#define ARCH_DISASSEMBLER_MODE CS_MODE_64

#define ARCH_JMP_PATTERN_BYTE_CNT 4

#define ARCH_MAX_NEG_JMP_REL -2147483648 /* -2^31     */
#define ARCH_MAX_POS_JMP_REL  2147483647 /*  2^31 - 1 */

/*
 * Internal to x86-64.
 */
#define ABS_CALL_SIZE              6u
#define ABS_JMP_SIZE               6u
#define ADDRESS_SIZE               8u
#define CALL_INSN_SIZE             5u
#define JMP_INSN_SIZE              5u
#define JMP8_INSN_SIZE             2u
#define JMP8                       0xeb
#define LANDING_PAD_SIZE           9u
#define TRAMPOLINE_ENTRY_SIZE      (ABS_JMP_SIZE + ADDRESS_SIZE)


#endif
