/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_ARCH_PROBE_H
#define LIBPATCH_ARCH_PROBE_H

struct patch_exec_context;

/*
 * NOTE!  Do not re-order members of this struct!
 */
struct probe_descriptor {
	u8      states;
	u8      ret_offset;
	union {
		void   *align_label;
		void  (*procedure)(struct patch_exec_context *, u8);
	};
	uptr    real_pc;
	void   *user_data;
	uptr    continuation;
} __packed;

#endif	/* LIBPATCH_ARCH_PROBE_H */
