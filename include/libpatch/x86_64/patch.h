/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_X86_64_PATCH_H
#define LIBPATCH_X86_64_PATCH_H

#define PATCH_ARCH_GREGS_COUNT 15

#define PATCH_X86_64_RAX 0
#define PATCH_X86_64_RBX 1
#define PATCH_X86_64_RCX 2
#define PATCH_X86_64_RDX 3
#define PATCH_X86_64_RSI 4
#define PATCH_X86_64_RDI 5
#define PATCH_X86_64_RBP 6
#define PATCH_X86_64_R8  7
#define PATCH_X86_64_R9  8
#define PATCH_X86_64_R10 9
#define PATCH_X86_64_R11 10
#define PATCH_X86_64_R12 11
#define PATCH_X86_64_R13 12
#define PATCH_X86_64_R14 13
#define PATCH_X86_64_R15 14

typedef uint64_t patch_reg;

#endif
