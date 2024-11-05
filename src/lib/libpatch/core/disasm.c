/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <capstone.h>

#include "arch/const.h"
#include "core/disasm.h"
#include "core/dwarf.h"
#include "core/global.h"
#include "core/last-error.h"
#include "utils/alloc.h"
#include "utils/list.h"

static csh disassembler;

static struct cds_hlist_head *dfunc_cache = NULL;
static size_t cache_stat = 0;
static size_t lookup_total_stat = 0;
static size_t lookup_fail_stat = 0;
static u64 memory_allocated_stat = 0;
static u64 memory_live_stat = 0;

static inline const char *CS_ERR(void)
{
	return cs_strerror(cs_errno(disassembler));
}

static struct insn *cs_insn_to_struct(cs_insn *cs_insns, size_t insns_cnt)
{
	struct insn *insns = xcalloc(insns_cnt, sizeof(struct insn));

	for (size_t k=0; k<insns_cnt; ++k) {
		insns[k].address = cs_insns[k].address;
		insns[k].size    = cs_insns[k].size;
		memcpy(&insns[k].bytes, &cs_insns[k].bytes, cs_insns[k].size);
	}

	return insns;
}

static struct dfunc *make_dfunc(const char *mod_sym, const char *func_sym,
				uptr func_addr, size_t func_size,
				cs_insn *insns, size_t insns_cnt)
{
	struct dfunc *dfunc;
	uptr *addresses;
	size_t index;

	dfunc = xmalloc(sizeof(*dfunc));

	dfunc->module      = mod_sym;
	dfunc->sym         = func_sym;
	dfunc->insns       = cs_insn_to_struct(insns, insns_cnt);
	dfunc->insns_cnt   = insns_cnt;
	dfunc->cfa_offsets = xmalloc(insns_cnt * sizeof(s64));
	dfunc->cfa_defined = xmalloc(insns_cnt * sizeof(bool));
	dfunc->addr        = func_addr;
	dfunc->size        = func_size;
	dfunc->ref_cnt     = 0;

	make_dfunc_arch(dfunc, &dfunc->arch, insns, insns_cnt);

	cds_hlist_init(&dfunc->hnode);

	assert_pow2(hash_table_bucket_count);

	index = dfunc->addr & (hash_table_bucket_count - 1);

	cds_hlist_add_head(&dfunc->hnode, &dfunc_cache[index]);

	addresses = xmalloc(insns_cnt * sizeof(uptr));

	for (size_t k=0; k<insns_cnt; ++k) {
		addresses[k] = insns[k].address;
	}

	dwarf_cfa_offsets(addresses,
			  dfunc->cfa_offsets,
			  dfunc->cfa_defined,
			  insns_cnt);

	xfree(addresses);

	/* Stat block. */
	{
		cache_stat++;
		memory_allocated_stat += sizeof(*dfunc);
		memory_live_stat      += sizeof(*dfunc);
	}

	return dfunc;
}

static void drop_dfunc(struct dfunc *dfunc)
{
	cds_hlist_del(&dfunc->hnode);

	drop_dfunc_arch(&dfunc->arch);

	xfree(dfunc->insns);

	xfree(dfunc->cfa_offsets);
	xfree(dfunc->cfa_defined);

	xfree(dfunc);

	/* Stat lock. */
	{
		--cache_stat;
		memory_live_stat -= sizeof(*dfunc);
	}
}

struct dfunc *lookup_dfunc(uptr addr)
{
	size_t index;
	struct dfunc *dfunc;
	struct cds_hlist_head *head;

	assert_pow2(hash_table_bucket_count);

	index = addr & (hash_table_bucket_count - 1);

	head = &dfunc_cache[index];

	++lookup_total_stat;

	cds_hlist_for_each_entry_2(dfunc, head, hnode) {
		if (dfunc->addr == addr) {
			return dfunc;
		}
	}

	++lookup_fail_stat;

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

patch_status init_disasm(void)
{
	struct opt {
		cs_opt_type type;
		size_t      value;
	};

	cs_err err;

	patch_status ret = PATCH_BUG;

	struct opt opts[] = {
		{ CS_OPT_DETAIL, CS_OPT_ON },
		{ CS_OPT_SYNTAX, CS_OPT_SYNTAX_ATT }
	};

	err = cs_open(ARCH_DISASSEMBLER_ARCH,
		      ARCH_DISASSEMBLER_MODE,
		      &disassembler);

	if (err) {
		ret = push_error(PATCH_ERR_DISASM,
				 "error while opening capstone",
				 "#:error %s",
				 cs_strerror(err));
		goto open_err;
	}

	for (size_t i=0; i<array_size(opts); ++i) {
		err = cs_option(disassembler, opts[i].type, opts[i].value);
		if (err) {
			ret = push_error(PATCH_ERR_DISASM,
					 "error while configuring capstone",
					 "#:option (%d, %zu) #:error %s",
					 opts[i].type, opts[i].value,
					 cs_strerror(err));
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

void fini_disasm(void)
{
	flush_disasm_cache();

	for (size_t k=0; k<hash_table_bucket_count; ++k) {
		assert(cds_hlist_head_empty(&dfunc_cache[k]));
	}

	xfree(dfunc_cache);
	dfunc_cache = NULL;

	cs_close(&disassembler);
}

patch_status disasm_func(const char *mod_sym, const char *func_sym,
			 ulong func_addr, size_t func_size,
			 struct dfunc **pdfunc)
{
	patch_status ret = PATCH_BUG;
	size_t cnt;
	struct dfunc *dfunc;
	cs_insn *insns;

	dfunc = lookup_dfunc(func_addr);

	if (dfunc) {
		ret = PATCH_OK;
		goto found;
	}

	cnt = cs_disasm(disassembler,
			cast(const u8*, func_addr),
			func_size,
			func_addr,
			0,
			&insns);

	if (cnt <= 0) {
		ret = push_error(PATCH_ERR_DISASM,
				 "failed to disassemble function",
				 "#:function <%s>: %p #:error %s",
				 func_sym, cast(void*, func_addr),
				 CS_ERR());
		goto out;
	}

	ret   = PATCH_OK;
	dfunc = make_dfunc(mod_sym, func_sym,
			   func_addr, func_size,
			   insns, cnt);

	cs_free(insns, cnt);
found:
	*pdfunc = dfunc;
out:
	return ret;
}

patch_status regs_access(const cs_insn *insn,
			 cs_regs regs_read, u8 *read_count,
			 cs_regs regs_write, u8 *write_count)
{
	patch_status ret = PATCH_BUG;
	cs_err err;

	err = cs_regs_access(disassembler, insn,
			     regs_read, read_count,
			     regs_write, write_count);

	if (CS_ERR_OK == err) {
		ret = PATCH_OK;
	} else {
		ret = push_error(PATCH_ERR_DISASM,
				 "error while getting registers accesses of instruction",
				 "#:instruction %s %s #:error %s",
				 insn->mnemonic, insn->op_str,
				 cs_strerror(err));
	}

	return ret;
}

void dump_disasm(FILE *fp)
{
	fputs("disasm:\n", fp);
	fprintf(fp,
		"\t#:cached-function  %zu\n"
		"\t#:total-lookup     %zu\n"
		"\t#:success-ratio    %.2f\n"
		"\t#:memory-allocated %" PRIu64 "\n"
		"\t#:memory-live      %" PRIu64 "\n",
		cache_stat,
		lookup_total_stat,
		(lookup_total_stat - lookup_fail_stat) /
		cast(float, lookup_total_stat),
		memory_allocated_stat,
		memory_live_stat);
	fputc('\n', fp);

}

cs_insn *make_cs_insn(void)
{
	return cs_malloc(disassembler);
}

void drop_cs_insn(cs_insn *insn)
{
	cs_free(insn, 1);
}

void struct_to_cs_insn(struct insn *insn, cs_insn *cs_insn)
{
	const u8 *code   = cast(const u8*, &insn->bytes);
	size_t code_size = insn->size;
	u64 address      = insn->address;

	if (unlikely(!cs_disasm_iter(disassembler, &code, &code_size, &address,
				     cs_insn))) {
		panic("failed to go back to Capstone: %s", CS_ERR());
	}
}
