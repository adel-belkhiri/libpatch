/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_X86_64_DWARF_H
#define LIBPATCH_X86_64_DWARF_H

#include "core/common.h"

/* Whether threads can run the NOPs of a hole. */
enum hole_kind {
	HOLE_UNUSED,		/* Not looked at yet. */
	HOLE_UNREACHABLE,
	HOLE_EXECUTED,
	HOLE_UNUSABLE,		/* Could not be determined. */
};

struct hole_state {
	enum hole_kind kind;
	u8            *occupied;
	u8            *original; /* Bytes of an executed hole. */
};

struct dw_module_arch {
	struct region *holes;
	struct hole_state *states; /* One per hole, allocated on first use. */
	u64	       used_stat;
	u64            total_size_stat;
	u64            used_size_stat;
};

extern bool dwarf_acquire_hole(uptr target, size_t require_size,
				       uptr *begin, size_t *size);

extern void dwarf_release_hole(uptr begin, size_t size);

#endif /* LIBPATCH_X86_64_DWARF_H */
