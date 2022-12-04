/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <capstone/capstone.h>

#include "core/internal.h"
#include "utils/list.h"

static csh disassembler;

#define CS_ERR cs_strerror(cs_errno(disassembler))

static struct cds_hlist_head *dfunc_cache = NULL;

static struct dfunc *make_dfunc(const char *sym, size_t fsize,
				cs_insn *insns, size_t insns_cnt)
{
	struct dfunc *dfunc;
	size_t index;

	dfunc = xmalloc(sizeof(*dfunc));

	dfunc->sym       = strdup(sym);
	dfunc->insns     = insns;
	dfunc->insns_cnt = insns_cnt;
	dfunc->size      = fsize;

	make_dfunc_arch(dfunc, &dfunc->arch);

	dfunc->hnode.next = NULL;
	dfunc->hnode.prev = NULL;

	assert_pow2(hash_table_bucket_count);
	index = dfunc_origin(dfunc) & (hash_table_bucket_count - 1);

	cds_hlist_add_head(&dfunc->hnode, &dfunc_cache[index]);

	return dfunc;
}

static void drop_dfunc(struct dfunc *dfunc)
{
	cds_hlist_del(&dfunc->hnode);

	drop_dfunc_arch(&dfunc->arch);

	cs_free(dfunc->insns, dfunc->insns_cnt);

	free(dfunc->sym);
	xfree(dfunc);
}

static struct dfunc *lookup_dfunc(uptr addr)
{
	size_t index;
	struct dfunc *dfunc;
	struct cds_hlist_head *head;

	assert_pow2(hash_table_bucket_count);
	index = addr & (hash_table_bucket_count - 1);

	head = &dfunc_cache[index];

	cds_hlist_for_each_entry_2(dfunc, head, hnode) {
		if (dfunc_origin(dfunc) == addr) {
			return dfunc;
		}
	}

	return NULL;
}

void flush_disasm_cache(void)
{
	for (size_t i=0; i<hash_table_bucket_count; ++i) {

		struct dfunc *dfunc, *tmp;

		cds_hlist_for_each_entry_safe_2(dfunc, tmp,
						&dfunc_cache[i],
						hnode) {
			if (0 == dfunc->ref_cnt) {
				drop_dfunc(dfunc);
			}
		}
	}
}

patch_err init_disasm(void)
{
	struct opt {
		cs_opt_type type;
		size_t      value;
	};

	cs_err err;

	patch_err ret = PATCH_BUG;

	struct opt opts[] = {
		{ CS_OPT_DETAIL, CS_OPT_ON },
		{ CS_OPT_SYNTAX, CS_OPT_SYNTAX_ATT }
	};

	err = cs_open(DISASSEMBLER_ARCH, DISASSEMBLER_MODE, &disassembler);

	if (err) {
		tracef("cs_open(): %s", cs_strerror(err));
		ret = PATCH_EDISASM;
		goto open_err;
	}

	for (size_t i=0; i<array_size(opts); ++i) {
		err = cs_option(disassembler, opts[i].type, opts[i].value);
		if (err) {
			tracef("cs_option(%d, %zu): %s",
			       opts[i].type, opts[i].value,
			       cs_strerror(err));
			ret = PATCH_EDISASM;
			goto option_err;
		}
	}

	dfunc_cache = xcalloc(hash_table_bucket_count,
			      sizeof(struct cds_hlist_head));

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

	flush_disasm_cache();

	err = cs_close(&disassembler);

	if (CS_ERR_OK != err) {
		tracef("fini_disasm(): %s", cs_strerror(err));
		ret = PATCH_EFINI;
	} else {
		ret = PATCH_OK;
	}

	return ret;
}

static patch_err disasm_func(const char *fsym, ulong faddr,
			     size_t fsize, struct dfunc **pdfunc)
{
	size_t cnt;
	patch_err ret;
	struct dfunc *dfunc;
	cs_insn *insns;

	dfunc = lookup_dfunc(faddr);

	if (dfunc) {
		ret = PATCH_OK;
		goto found;
	}

	cnt = cs_disasm(disassembler,
			cast(const u8*, faddr),
			fsize,
			faddr,
			0,
			&insns);

	if (cnt <= 0) {
		tracef("failed to disassemble function <%s>: %p: %s",
		       fsym, cast(void*, faddr), CS_ERR);
		ret = PATCH_EDISASM;
		goto out;
	}

	ret   = PATCH_OK;
	dfunc = make_dfunc(fsym, fsize, insns, cnt);
found:
	*pdfunc = dfunc;
out:
	return ret;
}

static patch_err found_offset(uptr addr, const struct dfunc *dfunc, size_t *insn_offset)
{
	patch_err ret;

	ret = PATCH_EDISASM;

	for (size_t i=0; i<dfunc->insns_cnt; ++i) {

		uptr insn_addr = dfunc->insns[i].address;

		if (insn_addr > addr) {
			tracef("Found %p in <%s> but address is not aligned on instruction boundary",
			       cast(void*, addr), dfunc->sym);
			break;
		}

		if (insn_addr == addr) {
			ret          = PATCH_OK;
			*insn_offset = i;
			break;
		}
	}

	return ret;
}

static patch_err found_fentry(const struct dfunc *dfunc, size_t *insn_offset)
{
	return found_fentry_arch(dfunc, insn_offset);
}

patch_err disasm_at(u64 flags, uptr addr, size_t *insn_offset,
		    struct dfunc **pdfunc)
{
	uptr faddr;
	size_t fsize;
	const char *fsym;
	patch_err ret = PATCH_BUG;

	ret = dwarf_addr_info(addr, &faddr, &fsize, &fsym);

	if (PATCH_OK != ret) {
		goto out;
	}

	ret = disasm_func(fsym, cast(ulong, faddr), fsize, pdfunc);

	if (PATCH_OK != ret) {
		goto out;
	}

	if (PATCH_FENTRY & flags) {
		ret = found_fentry(*pdfunc, insn_offset);
	} else {
		ret = found_offset(addr, *pdfunc, insn_offset);
	}
out:
	return ret;
}

patch_err disasm_at2(u64 flags, const char *fsym,
		     size_t *insn_offset, struct dfunc **pdfunc)
{
	uptr faddr;
	size_t fsize;
	struct dfunc *dfunc;
	patch_err ret = PATCH_BUG;

	ret = dwarf_sym_info(fsym, &faddr, &fsize);

	if (PATCH_OK != ret) {
		goto out;
	}

	ret = disasm_func(fsym, cast(ulong, faddr), fsize, &dfunc);

	if (PATCH_OK != ret) {
		goto out;
	}

	if (PATCH_FENTRY & flags) {
		ret = found_fentry(dfunc, insn_offset);
	} else if (*insn_offset < dfunc->insns_cnt){
		ret = PATCH_OK;
	} else {
		tracef("Instruction offset too large; max-offset=%zu",
		       dfunc->insns_cnt);
		ret = PATCH_EDISASM;
		goto out;
	}

	*pdfunc = dfunc;
out:
	return ret;
}

patch_err regs_access(const cs_insn *insn,
		      cs_regs regs_read, u8 *read_count,
		      cs_regs regs_write, u8 *write_count)
{
	cs_err err;
	patch_err ret;

	err = cs_regs_access(disassembler, insn,
			     regs_read, read_count,
			     regs_write, write_count);

	if (CS_ERR_OK == err) {
		ret = PATCH_OK;
	} else {
		tracef("Error while getting registers accesses of instruction: %s",
		       cs_strerror(err));
		ret = PATCH_EDISASM;
	}

	return ret;
}
