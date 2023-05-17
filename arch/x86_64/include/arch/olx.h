#ifndef LIBPATCH_X86_64_OLX_H
#define LIBPATCH_X86_64_OLX_H

#include "core/common.h"
#include "core/disasm.h"

extern void make_olx(cs_insn *insns, size_t insns_cnt, uptr k,
		     u16 *offsets,
		     uptr *olx_addr,
		     size_t *olx_size);

#endif /* LIBPATCH_X86_64_OLX_H */
