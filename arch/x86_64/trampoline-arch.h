/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_TRAMPOLINE_ARCH_H
#define LIBPATCH_TRAMPOLINE_ARCH_H

#define JMP_PATTERN_SLOT_CNT 4

#define MAX_NEG_JMP_REL -2147483648 /* -2^31     */
#define MAX_POS_JMP_REL  2147483647 /*  2^31 - 1 */

#endif
