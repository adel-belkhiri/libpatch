/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dlfcn.h>
#include <elf.h>
#include <link.h>

#include "core/internal.h"

static size_t get_function_insns(ulong func_addr, size_t func_size, cs_insn **insns)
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

patch_err_t resolve_addr(uptr addr,
			 const char **func_name, size_t *insn_offset,
			 cs_insn **insns, size_t *insns_cnt)
{
	Dl_info info;
	Elf64_Sym *sym;
	int err;
	patch_err_t ret;

	INIT_ERR(ret);

	ret = PATCH_EINVAL;

	err = dladdr1(cast(void*, addr),
		      &info, cast(void**, &sym), RTLD_DL_SYMENT);

	if (err && info.dli_saddr && sym) {

		size_t cnt;
		cs_insn *tmp;

		cnt = get_function_insns(cast(ulong, info.dli_saddr),
					 sym->st_size,
					 &tmp);

		for (size_t i=0; i<cnt; ++i) {

			if (tmp[i].address > addr) {
				break;
			}

			if (tmp[i].address == addr) {
				ret          = PATCH_OK;
				*func_name   = info.dli_sname;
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

patch_err_t resolve_function_insn(const char *func_name, size_t insn_offset,
				  uptr *paddr, cs_insn **insns,
				  size_t *insns_cnt)

{
	Dl_info info;
	Elf64_Sym *sym;
	int err;
	void *addr;
	patch_err_t ret;

	INIT_ERR(ret);

	ret = PATCH_EINVAL;

	dlerror();

	addr = dlsym(RTLD_DEFAULT, func_name);

	if (NULL == addr) {

		char *err_str = dlerror();

		if (err_str) {
			goto no_sym;
		}
	}

	err = dladdr1(addr, &info, cast(void**, &sym), RTLD_DL_SYMENT);

	if (err && info.dli_saddr && sym) {

		size_t cnt;
		cs_insn *tmp;

		cnt = get_function_insns(cast(ulong, info.dli_saddr),
					 sym->st_size, &tmp);

		if (cnt > insn_offset) {
			ret        = PATCH_OK;
			*paddr     = tmp[insn_offset].address;
			*insns     = tmp;
			*insns_cnt = cnt;
		} else {
			cs_free(tmp, cnt);
		}
	}

no_sym:
	RETURN_ERR(ret);
}
