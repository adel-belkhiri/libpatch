/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include <capstone.h>
#include <olx/olx.h>

#include <libpatch/patch.h>

#include "arch/const.h"
#include "arch/olx.h"
#include "core/olx.h"
#include "utils/alloc.h"
#include "utils/bv.h"

void make_olx(struct insn *insns, size_t insns_cnt,
	      uptr continuation,
	      u16 *offsets,
	      uptr *olx_addr,
	      size_t *olx_size,
	      const struct probe_descriptor *olx_descriptor)
{
	olx_stream stream;
	u64 offset;

	(void) olx_make(&stream);

	for (size_t k=0; k<insns_cnt; ++k) {

		(void) olx_stream_current_instruction_offset(stream, &offset);

		offsets[k] = offset;

		(void) olx_add_instruction_and_relocate(stream,
							insns[k].bytes,
							insns[k].size,
							insns[k].address);
	}


	if (olx_descriptor) {

		u8 prologue[] = {
			/* lea -128(%rsp), %rsp */
			0x48, 0x8d, 0x64, 0x24, 0x80,
			/* push %rbx */
			0x53,
		};

		(void) olx_add_instruction(stream,
					   &prologue,
					   sizeof(prologue));

		u8 load_descriptor[] = {
			/* lea DISP(%rip), %rbx */
			0x48, 0x8d, 0x1d, -1, -1, -1, -1,
		};

		(void) olx_add_instruction_referencing_data(stream,
							    &load_descriptor,
							    sizeof(load_descriptor),
							    3,
							    OLX_ENCODE32,
							    olx_descriptor,
							    sizeof(*olx_descriptor));

		u8 call[] = {
			/* call DISP(%rip) */
			0xff, 0x15, -1, -1, -1, -1,

		};

		(void) olx_add_instruction_referencing_data(stream,
							    &call,
							    sizeof(call),
							    2,
							    OLX_ENCODE32,
							    &continuation,
							    sizeof(continuation));
	} else {
		u8 jmp[] = {
			/* jmp DISP(%rip) */
			0xff, 0x25, -1, -1, -1, -1,

		};

		(void) olx_add_instruction_referencing_data(stream,
							    &jmp,
							    sizeof(jmp),
							    2,
							    OLX_ENCODE32,
							    &continuation,
							    sizeof(continuation));
	}

	(void) olx_flush(stream, make_olx_buffer, olx_addr, olx_size);

	(void) olx_drop(stream);
}
