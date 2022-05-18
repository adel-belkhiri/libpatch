/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dlfcn.h>
#include <elf.h>
#include <link.h>

#include "core/internal.h"

csh disassembler;

#define CS_ERR cs_strerror(cs_errno(disassembler))

patch_err init_disasm(void)
{
	struct opt {
		cs_opt_type type;
		size_t      value;
	};

	cs_err err;
	patch_err ret;

	struct opt opts[] = {
		{ CS_OPT_DETAIL, CS_OPT_ON },
		{ CS_OPT_SYNTAX, CS_OPT_SYNTAX_ATT }
	};

	INIT_ERR(ret, "init_disasm()");

	err = cs_open(DISASSEMBLER_ARCH, DISASSEMBLER_MODE, &disassembler);

	if (err) {
		err_push("cs_open(): %s", cs_strerror(err));
		ret = PATCH_EDISASM;
		goto open_err;
	}

	for (size_t i=0; i<array_size(opts); ++i) {
		err = cs_option(disassembler, opts[i].type, opts[i].value);
		if (err) {
			err_push("cs_option(%d, %zu): %s",
				 opts[i].type, opts[i].value,
				 cs_strerror(err));
			ret = PATCH_EDISASM;
			goto option_err;
		}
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
	cs_err err;

	err = cs_close(&disassembler);

	if (CS_ERR_OK != err) {
		err_push("fini_disasm(): %s", cs_strerror(err));
		ret = PATCH_EFINI;
	} else {
		ret = PATCH_OK;
	}

	return ret;
}

static patch_err disasm_func(ulong faddr, size_t fsize, cs_insn **insns, size_t *pcnt)
{
	size_t cnt;
	patch_err ret;

	cnt = cs_disasm(disassembler,
			cast(const u8*, faddr),
			fsize,
			faddr,
			0,
			insns);

	if (cnt > 0) {
		ret = PATCH_OK;
	} else {
		err_push("disasm_func(%p, %zu): %s",
			 cast(void*, faddr), fsize, CS_ERR);
		ret = PATCH_EDISASM;
	}

	*pcnt = cnt;

	return ret;
}

patch_err disasm_at(uptr addr, uptr *pfaddr, size_t *insn_offset,
		    cs_insn **insns, size_t *insns_cnt)
{
	patch_err ret;
	uptr faddr;
	size_t fsize;
	size_t cnt;
	cs_insn *tmp;
	const char *fsym;

	INIT_ERR(ret, "disasm_at(%p)", cast(void*, addr));

	ret = dwarf_addr_info(addr, &faddr, &fsize, &fsym);

	if (PATCH_OK != ret) {
		goto out;
	}

	ret = disasm_func(cast(ulong, faddr), fsize, &tmp, &cnt);

	if (0 == cnt) {
		goto out;
	}

	for (size_t i=0; i<cnt; ++i) {

		if (tmp[i].address > addr) {
			err_push("Found %p <%s> but address is not aligned on instruction boundary",
				 cast(void*, faddr), fsym);
			ret = PATCH_EDISASM;
			break;
		}

		if (tmp[i].address == addr) {
			ret          = PATCH_OK;
			*pfaddr      = faddr;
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

patch_err disasm_at2(const char *func_sym, size_t insn_offset,
		     uptr *paddr, uptr *pfaddr,
		     cs_insn **insns, size_t *insns_cnt)
{
	patch_err ret;
	uptr faddr;
	size_t fsize;
	size_t cnt;
	cs_insn *tmp;

	INIT_ERR(ret, "disasm_at2(func_sym=\"%s\", insn_offset=%zu)", func_sym, insn_offset);

	ret = dwarf_sym_info(func_sym, &faddr, &fsize);

	if (PATCH_OK != ret) {
		goto out;
	}

	ret = disasm_func(cast(ulong, faddr), fsize, &tmp, &cnt);

	if (0 == cnt) {
		goto out;
	}

	if (insn_offset < cnt) {
		ret         = PATCH_OK;
		*insns      = tmp;
		*insns_cnt  = cnt;
		*paddr      = tmp[insn_offset].address;
		*pfaddr     = faddr;
	} else {
		err_push("Instruction offset too large; max-offset=%zu", cnt);
		ret = PATCH_EDISASM;
		cs_free(tmp, cnt);
	}
out:
	return ret;
}
