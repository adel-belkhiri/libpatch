#ifndef LIBPATCH_ARCH_OLX_H
#define LIBPATCH_ARCH_OLX_H

#include "arch/probe.h"
#include "core/common.h"
#include "core/disasm.h"
#include "core/trampoline.h"

extern void make_olx(struct insn *insns, size_t insns_cnt, uptr k,
		     u16 *offsets,
		     uptr *olx_addr,
		     size_t *olx_size,
		     const struct probe_descriptor *olx_descriptor);

#endif /* LIBPATCH_ARCH_OLX_H */
