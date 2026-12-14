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

/*
 * A landing pad allocated while relocating a region instruction into the OLX
 * buffer.  Recorded during the initial build (connect_patch_flow) so that an
 * overlap rebuild (patch_rebuild_olx_for_overlap), which has no fresh
 * trampoline space to carve pads from, can replay the exact same pad address
 * for an identical (source, continuation, is_call) relocation request.
 */
struct landing_pad_record {
	uptr source;
	uptr continuation;
	int  is_call;
	uptr pad;
};

struct patch_struct_arch {
	enum patch_arch_algo algo;
	u8                   nop_pad;
	s8                   nop_off;
	uptr                 nop_begin;
	size_t               nop_size;
	uptr                 continuation_pad;
	uptr                 olx_resolver_wr;
	/*
	 * olx_offsets[k] is the offset of region instruction k's relocated bytes
	 * inside the OLX buffer (used to map an OLX fault PC back to its original,
	 * see patch_olx_original_pc).  For an emulated call (see
	 * relocated_calls_return_to_origin() in patch.c) it is the relocated
	 * call or jump, after the push of the return address.
	 *
	 * entry_offsets[k] is the offset at which a thread should *enter* the OLX
	 * to execute region instruction k.  When k carries an overlap child it
	 * points at the child's pre-handler (so the SIGTRAP forward map runs the
	 * probe before the instruction); otherwise it equals olx_offsets[k].
	 */
	u16                  olx_offsets[ARCH_MAX_REGION_INSN];
	u16                  entry_offsets[ARCH_MAX_REGION_INSN];
	u8                   region[ARCH_MAX_REGION_SIZE];

	/* +1 for the program-continuation pad in addition to per-insn pads. */
	struct landing_pad_record landing_pads[ARCH_MAX_REGION_INSN + 1];
	size_t                    landing_pads_cnt;
};

#endif /* LIBPATCH_X86_64_PATCH_H */
