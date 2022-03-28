/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dlfcn.h>
#include <elf.h>
#include <link.h>

#include "core/internal.h"

static size_t disasm_func(ulong func_addr, size_t func_size, cs_insn **insns)
{
	size_t cnt;

	cnt = cs_disasm(disassembler,
			cast(const u8*, func_addr),
			func_size,
			func_addr,
			0,
			insns);
	return cnt;
}

patch_err disasm_at(uptr func_addr, uptr addr, size_t *insn_offset,
			cs_insn **insns, size_t *insns_cnt)
{
	Dl_info info;
	Elf64_Sym *sym;
	int err;
	patch_err ret;
	void *dlwho;

	INIT_ERR(ret);

	ret = PATCH_EINVAL;

	dlwho = cast(void*, 0 == func_addr ? addr : func_addr);
	err   = dladdr1(dlwho, &info, cast(void**, &sym), RTLD_DL_SYMENT);

	if (err && info.dli_saddr && sym) {

		size_t cnt;
		cs_insn *tmp;

		cnt = disasm_func(cast(ulong, info.dli_saddr),
				  sym->st_size,
				  &tmp);

		for (size_t i=0; i<cnt; ++i) {

			if (tmp[i].address > addr) {
				break;
			}

			if (tmp[i].address == addr) {
				ret          = PATCH_OK;
				*insn_offset = i;
				*insns       = tmp;
				*insns_cnt   = cnt;
				goto okay;
			}
		}

		cs_free(tmp, cnt);
	}

okay:
	RETURN_ERR(ret);
}

