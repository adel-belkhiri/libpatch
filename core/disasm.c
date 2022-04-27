/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dlfcn.h>
#include <elf.h>
#include <link.h>

#include "core/internal.h"

csh disassembler;

patch_err init_disasm(void)
{
	cs_err err;
	patch_err ret;

	err = cs_open(DISASSEMBLER_ARCH, DISASSEMBLER_MODE, &disassembler);

	if (err) {
		ret = PATCH_EDISASM;
		goto open_err;
	}

	err = (cs_option(disassembler, CS_OPT_DETAIL, CS_OPT_ON) |
	       cs_option(disassembler, CS_OPT_SYNTAX, CS_OPT_SYNTAX_ATT));

	if (err) {
		ret = PATCH_EDISASM;
		goto option_err;
	}

	ret = PATCH_OK;

	goto okay;

option_err:
	cs_close(&disassembler);
open_err:
okay:
	return ret;
}

patch_err fini_disasm(void)
{
	patch_err ret;

	if (CS_ERR_OK != cs_close(&disassembler)) {
		ret = PATCH_EFINI;
	} else {
		ret = PATCH_OK;
	}

	return ret;
}

static size_t disasm_func(ulong faddr, size_t fsize, cs_insn **insns)
{
	size_t cnt;

	cnt = cs_disasm(disassembler,
			cast(const u8*, faddr),
			fsize,
			faddr,
			0,
			insns);
	return cnt;
}

patch_err disasm_at(uptr addr, size_t *insn_offset,
		    cs_insn **insns, size_t *insns_cnt)
{
	patch_err ret;
	uptr faddr;
	size_t fsize;
	size_t cnt;
	cs_insn *tmp;
	const char *fsym;

	ret = dwarf_addr_info(addr, &faddr, &fsize, &fsym);

	if (PATCH_OK != ret) {
		goto out;
	}

	cnt = disasm_func(cast(ulong, faddr), fsize, &tmp);
	ret = PATCH_EDISASM;

	for (size_t i=0; i<cnt; ++i) {

		if (tmp[i].address > addr) {
			break;
		}

		if (tmp[i].address == addr) {
			ret          = PATCH_OK;
			*insn_offset = i;
			*insns       = tmp;
			*insns_cnt   = cnt;
			goto out;
		}
	}

	cs_free(tmp, cnt);
out:
	return ret;
}

patch_err disasm_at2(const char *func_sym, size_t insn_offset, cs_insn **insns, size_t *insns_cnt)
{
	patch_err ret;
	uptr faddr;
	size_t fsize;
	size_t cnt;
	cs_insn *tmp;

	ret = dwarf_sym_info(func_sym, &faddr, &fsize);

	if (PATCH_OK != ret) {
		goto out;
	}

	cnt = disasm_func(cast(ulong, faddr), fsize, &tmp);

	if (insn_offset < cnt) {
		ret        = PATCH_OK;
		*insns     = tmp;
		*insns_cnt = cnt;
	} else {
		ret = PATCH_EDISASM;
		cs_free(tmp, cnt);
	}
out:
	return ret;
}
