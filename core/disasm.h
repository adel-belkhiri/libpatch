#ifndef LIBPATCH_CORE_DISASM_H
#define LIBPATCH_CORE_DISASM_H

#include <capstone/capstone.h>

#include "libpatch/patch.h"

extern csh disassembler;

extern patch_err disasm_at(uptr patch_addr, uptr *faddr, size_t *insn_offset, cs_insn **insns, size_t *insns_cnt);
extern patch_err disasm_at2(const char *func_sym, size_t insn_offset, uptr *paddr, uptr *pfaddr, cs_insn **insns, size_t *insns_cnt);
extern patch_err init_disasm(void);
extern patch_err fini_disasm(void);

#endif
