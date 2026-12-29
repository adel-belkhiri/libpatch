/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>

#include <capstone.h>

#include "arch/const.h"
#include "arch/dwarf.h"
#include "arch/sync.h"
#include "core/disasm.h"
#include "core/dwarf.h"
#include "core/gc.h"
#include "core/wxe.h"
#include "utils/alloc.h"
#include "utils/buf.h"

/* Longest NOP of nop_insn_size(). */
#define MAX_NOP_SIZE 11

static gc_mod dwarf_gc;

static void reclaim_holes(struct mod_region *regions, size_t regions_cnt)
{
	for (size_t i=0; i<regions_cnt; ++i) {
		dwarf_release_hole(regions[i].begin, regions[i].size);
	}
}

patch_status init_dwarf_arch(void)
{
	dwarf_gc = gc_register_module("dwarf", reclaim_holes);

	return PATCH_OK;
}

void make_module_arch(struct dw_module *mod)
{
	gc_add_pool(dwarf_gc,
		    mod->begin,
		    mod->end - mod->begin);
}

void drop_module_arch(struct dw_module *mod)
{
	if (mod->arch.states) {
		for (size_t i = 0; i < buf_cnt(mod->arch.holes); ++i) {
			xfree(mod->arch.states[i].occupied);
			xfree(mod->arch.states[i].original);
		}
		xfree(mod->arch.states);
	}

	if (mod->arch.holes) {
		buf_del(mod->arch.holes);
	}
}

static struct region *find_module_hole(struct dw_module *mod, uptr target)
{
	size_t lo, hi;

	if (!mod->arch.holes) {
		return NULL;
	}

	lo = 0;
	hi = buf_cnt(mod->arch.holes);

	while (lo < hi) {

		size_t i;
		struct region *hole;

		i    = (lo + hi) / 2;
		hole = &mod->arch.holes[i];

		if (target < hole->begin) {
			hi = i;
		} else if (target > hole->begin) {
			if (target < hole->begin + hole->size) {
				return hole;
			}
			lo = i + 1;
		} else {
			return hole;
		}
	}

	return NULL;
}

/*
 * Size of the NOP instruction at BYTES, or 0 if there is none within MAX_SIZE
 * bytes.
 *
 * As defined in
 * <https://software.intel.com/en-us/download/intel-64-and-ia-32-architectures-sdm-combined-volumes-1-2a-2b-2c-2d-3a-3b-3c-3d-and-4>
 * Table 4-12. Recommended Multi-Byte Sequence of NOP instruction.
 *
 * Not sure where the last two are coming from.
 */
static size_t nop_insn_size(const u8 *bytes, size_t max_size)
{
	static const struct {
		u8 size;
		u8 bytes[MAX_NOP_SIZE];
	} nops[] = {
		/* nop */
		{ 1, { 0x90 } },
		/* xchg %ax, %ax */
		{ 2, { 0x66, 0x90 } },
		/* nopl(%rax) */
		{ 3, { 0x0f, 0x1f, 0x00 } },
		/* nopl 0x0(%rax) */
		{ 4, { 0x0f, 0x1f, 0x40, 0x00 } },
		/* nopl 0x0(%rax, %rax, 1) */
		{ 5, { 0x0f, 0x1f, 0x44, 0x00, 0x00 } },
		/* nopw (%rax, %rax, 1) */
		{ 6, { 0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00 } },
		/* nopl 0x0(%rax) */
		{ 7, { 0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00 } },
		/* nopl 0x0(%rax, %rax, 1) */
		{ 8, { 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 } },
		/* nopw 0x0(%rax, %rax, 1q) */
		{ 9, { 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 } },
		/* nopw %cs:0x0(%rax, %rax, 1) */
		{ 10, { 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 } },
		/* nopw %cs:(%rax, %rax) */
		{ 11, { 0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 } },
	};

	for (size_t i=0; i<array_size(nops); ++i) {
		if (nops[i].size <= max_size &&
		    0 == memcmp(bytes, nops[i].bytes, nops[i].size)) {
			return nops[i].size;
		}
	}

	return 0;
}

/*
 * A gap that holds only NOPs can still be executed.  Hand-written code can fall
 * through its trailing padding into the next function: glibc's __memcpy_chk
 * ends with `jb __chk_fail' and continues into memmove.  Look at the last
 * instruction before HOLE to tell.
 *
 * The function goes through the dfunc cache, which keeps the original bytes as
 * long as a patch exists in the function.
 */
static enum hole_kind classify_hole(const struct region *hole)
{
	uptr func_addr;
	size_t func_size;
	char *func_mod, *func_sym;
	struct dfunc *dfunc;
	const struct insn *last;
	cs_insn *insn;
	enum hole_kind kind = HOLE_EXECUTED;

	if (!dwarf_resolve(hole->begin - 1, &func_addr, &func_size,
			   &func_mod, &func_sym) ||
	    PATCH_OK != disasm_func(func_mod, func_sym, func_addr, func_size,
				    &dfunc)) {
		return HOLE_UNUSABLE;
	}

	last = &dfunc->insns[dfunc->insns_cnt - 1];

	if (last->address + last->size != hole->begin) {
		return HOLE_UNUSABLE;
	}

	insn = disasm_one_insn(last->bytes, last->size, last->address);

	if (!insn) {
		return HOLE_UNUSABLE;
	}

	switch (insn->id) {
	case X86_INS_JMP:	/* fall through */
	case X86_INS_LJMP:	/* fall through */
	case X86_INS_UD2:	/* fall through */
	case X86_INS_HLT:	/* fall through */
	case X86_INS_INT3:	/* fall through */
	case X86_INS_CALL:	/* Compilers end a function with a noreturn call. */
		kind = HOLE_UNREACHABLE;
		break;
	default:
		for (size_t gi=0; gi<insn->detail->groups_count; ++gi) {
			if (CS_GRP_RET == insn->detail->groups[gi] ||
			    CS_GRP_IRET == insn->detail->groups[gi]) {
				kind = HOLE_UNREACHABLE;
			}
		}
		break;
	}

	disasm_drop_one_insn(insn);

	return kind;
}

static struct hole_state *hole_state_of(struct dw_module *mod,
					const struct region *hole)
{
	struct hole_state *state;

	if (!mod->arch.states) {
		mod->arch.states = xcalloc(buf_cnt(mod->arch.holes),
					   sizeof(*mod->arch.states));
	}

	state = &mod->arch.states[hole - mod->arch.holes];

	if (HOLE_UNUSED == state->kind) {
		state->kind     = classify_hole(hole);
		state->occupied = xcalloc(hole->size, sizeof(u8));

		if (HOLE_EXECUTED == state->kind) {
			state->original = xcalloc(hole->size, sizeof(u8));
			memcpy(state->original, cast(void *, hole->begin), hole->size);
		}
	}

	return state;
}

/*
 * Find the NOP of an executed hole that has [OFFSET, OFFSET + SIZE) after its
 * first JMP8_INSN_SIZE bytes.
 */
static bool find_enclosing_nop(const struct region *hole,
			       const struct hole_state *state,
			       size_t offset, size_t size,
			       size_t *nop_offset, size_t *nop_size)
{
	size_t at = 0;

	while (at < hole->size) {
		size_t len = nop_insn_size(state->original + at, hole->size - at);

		assert(len);

		if (offset < at + len) {
			*nop_offset = at;
			*nop_size   = len;
			return (offset >= at + JMP8_INSN_SIZE &&
				offset + size <= at + len);
		}

		at += len;
	}

	return false;
}

/*
 * Replace the first two bytes of the instruction at ADDRESS while other threads
 * can execute it.  A single store within an aligned quadword: they execute
 * either the old instruction or the new one, see the AMD64 Architecture
 * Programmer's Manual Volume 2, section Asynchronous modification.
 */
static void store_insn_head(uptr address, const u8 *bytes)
{
	struct wxe_addr wxe;
	u16 head;

	assert((address & 7) != 7);

	memcpy(&head, bytes, sizeof(head));
	wxe_addresses_pair(&wxe, address);
	__asm__ volatile ("movw %1, %0" : "=m" (*cast(u8 (*)[2], wxe.wr)) : "r" (head));
}

/*
 * Reserve bytes in the middle of a NOP that threads can execute.
 *
 * Threads can be at the start of any NOP of the hole, but never inside one.  The
 * first two bytes become a short jump to the end of the NOP, so the padding
 * still leads to the next function and nobody but the patch reaches the
 * bytes after the jump.  They can be written once every core sees the jump.
 */
static bool acquire_nop_middle(const struct region *hole,
			       struct hole_state *state,
			       size_t offset, size_t size)
{
	size_t nop_offset, nop_size;
	uptr nop;

	if (!find_enclosing_nop(hole, state, offset, size,
				&nop_offset, &nop_size)) {
		return false;
	}

	nop = hole->begin + nop_offset;

	/* The jump could not be stored at once. */
	if ((nop & 7) == 7) {
		return false;
	}

	if (state->occupied[nop_offset]) {
		return false;
	}

	memset(state->occupied + nop_offset, 1, nop_size);
	store_insn_head(nop, (const u8[]) { JMP8, nop_size - JMP8_INSN_SIZE });
	sync_cores();

	return true;
}

/*
 * Put back the NOP around [OFFSET, OFFSET + SIZE).  No thread is in these bytes
 * anymore and the others still jump over them.
 */
static void release_nop_middle(const struct region *hole,
			       struct hole_state *state,
			       size_t offset, size_t size)
{
	struct wxe_addr wxe;
	size_t nop_offset, nop_size;
	uptr nop;

	if (!find_enclosing_nop(hole, state, offset, size,
				&nop_offset, &nop_size)) {
		panic("invalid reservation in executed NOP bytes at %p",
		      cast(void *, hole->begin + offset));
	}

	nop = hole->begin + nop_offset;

	wxe_addresses_pair(&wxe, nop + JMP8_INSN_SIZE);
	memcpy(cast(void *, wxe.wr),
	       state->original + nop_offset + JMP8_INSN_SIZE,
	       nop_size - JMP8_INSN_SIZE);
	sync_cores();
	store_insn_head(nop, state->original + nop_offset);
	sync_cores();
	memset(state->occupied + nop_offset, 0, nop_size);
}

static bool dwarf_acquire_module_hole(struct dw_module *mod,
				      uptr target, size_t require_size,
				      uptr *begin, size_t *size)
{
	struct region *hole = find_module_hole(mod, target);
	struct hole_state *state;
	size_t offset;

	if (!hole || !require_size || require_size > region_end(hole) - target) {
		return false;
	}

	state  = hole_state_of(mod, hole);
	offset = target - hole->begin;

	switch (state->kind) {
	case HOLE_UNREACHABLE:
		if (memchr(state->occupied + offset, 1, require_size)) {
			return false;
		}
		memset(state->occupied + offset, 1, require_size);
		break;
	case HOLE_EXECUTED:
		if (!acquire_nop_middle(hole, state, offset, require_size)) {
			return false;
		}
		break;
	default:
		return false;
	}

	*begin = target;
	*size = require_size;
	mod->arch.used_stat++;
	mod->arch.used_size_stat += require_size;
	return true;
}

bool dwarf_acquire_hole(uptr target, size_t require_size,
			uptr *begin, size_t *size)
{
	struct dw_module *mod;

	if (!dwarf_module_at(target, &mod)) {
		return false;
	}

	return dwarf_acquire_module_hole(mod,
					 target,
					 require_size,
					 begin, size);
}

static void dwarf_release_module_hole(struct dw_module *mod,
				      uptr begin, size_t size)
{
	struct region *hole = find_module_hole(mod, begin);
	struct hole_state *state;
	struct wxe_addr wxe_hole;
	size_t offset;

	if (!hole || !size || size > region_end(hole) - begin || !mod->arch.states) {
		panic("invalid NOP reservation in module %s", mod->name);
	}
	state  = &mod->arch.states[hole - mod->arch.holes];
	offset = begin - hole->begin;
	if (!state->occupied || memchr(state->occupied + offset, 0, size)) {
		panic("releasing unreserved NOP bytes in module %s", mod->name);
	}

	if (HOLE_EXECUTED == state->kind) {
		release_nop_middle(hole, state, offset, size);
	} else {
		wxe_addresses_pair(&wxe_hole, begin);
		memset(cast(void *, wxe_hole.wr), 0x90, size);
		memset(state->occupied + offset, 0, size);
	}
	mod->arch.used_stat--;
	mod->arch.used_size_stat -= size;
}

void dwarf_release_hole(uptr begin, size_t size)
{
	struct dw_module *mod;

	if (!dwarf_module_at(begin, &mod)) {
		panic("can't find module that contains address %p",
		      cast(void*, begin));
	}

	dwarf_release_module_hole(mod, begin, size);
}

void begin_add_module_arch(struct dw_module *mod)
{
	buf_new(mod->arch.holes);
}

void add_function_arch(struct dw_module *mod, struct dw_function *func)
{
	struct region region = {
		.begin = func->addr,
		.size  = func->size,
	};

	/*
	 * This is not a hole that is getting pushed, but a function region.
	 */
	buf_push(mod->arch.holes, &region);
}

static int cmp_region(const void *A, const void *B)
{
	const struct region *a, *b;

	a = A;
	b = B;

	if (a->begin < b->begin) {
		return -1;
	}

	if (a->begin > b->begin) {
		return 1;
	}

	return 0;
}

static struct region *uniq_regions(struct region *regions)
{
	struct region *new_regions;

	buf_new(new_regions);
	buf_push(new_regions, &regions[0]);

	for (size_t i=1; i<buf_cnt(regions); ++i) {
		if (regions[i].begin == regions[i - 1].begin) {
			if (regions[i - 1].size < regions[i].size) {
				new_regions[i - 1].size = regions[i].size;
			}
			continue;
		}
		buf_push(new_regions, &regions[i]);
	}

	buf_del(regions);

	return new_regions;
}

static struct region *trim_zeroes(struct region *regions)
{
	size_t rd, wr, len;

	len = buf_cnt(regions);

	wr = 0;
	for (rd=0; rd<len; ++rd) {
		if (regions[rd].size > 0) {
			if (rd != wr) {
				memcpy(&regions[wr], &regions[rd],
				       sizeof(struct region));
			}
			++wr;
		}
	}

	assert(wr <= rd);

	buf_truncate(regions, wr);
	buf_fit(regions);

	return regions;
}

void end_add_module_arch(struct dw_module *mod)
{
	struct region *regions = mod->arch.holes;

	/*
	 * Unique sort.
	 */
	qsort(regions,
	      buf_cnt(regions),
	      sizeof(struct region),
	      cmp_region);

	regions = uniq_regions(regions);

	/*
	 * The module has less than 2 functions so there can not be any hole.
	 */
	if (buf_cnt(regions) < 2) {
		buf_del(regions);
		mod->arch.holes = NULL;
		return;
	}

	for (size_t i=0; i<buf_cnt(regions) - 1; ++i) {

		size_t max_size;
		const u8 *bytes;
		size_t bi;

		regions[i].begin += regions[i].size;
		max_size = regions[i + 1].begin - regions[i].begin;

		bytes = cast(const u8*, regions[i].begin);
		for (bi=0; bi<max_size;) {
			size_t len = nop_insn_size(bytes + bi, max_size - bi);

			if (!len) {
				break;
			}

			bi += len;
		}

		/*
		 * Do not the block if there are valid instruction in it!
		 */
		if (bi != max_size) {
			regions[i].size = 0;
		} else {
			regions[i].size = bi;
		}

		/* Stat block. */
		{
			mod->arch.total_size_stat += bi;
		}
	}

	/* We can not form a hole with the last function. */
	(void) buf_pop(regions);

	mod->arch.holes = trim_zeroes(regions);
}

void dump_module_arch(const struct dw_module *mod, FILE *fp)
{
	fprintf(fp,
		"\t#:holes-count      %" PRIu64 "\n"
		"\t#:used-holes       %" PRIu64 "\n"
		"\t#:total-holes-size %" PRIu64 "\n"
		"\t#:used-holes-size  %" PRIu64 "\n",
		mod->arch.holes ? buf_cnt(mod->arch.holes) : 0,
		mod->arch.used_stat,
		mod->arch.total_size_stat,
		mod->arch.used_size_stat);
}
