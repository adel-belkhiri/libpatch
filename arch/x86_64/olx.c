/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include "core/internal.h"
#include "mem/alloc.h"
#include "mem/allocator.h"
#include "utils/page.h"

typedef struct bytevector {
	size_t cnt;
	size_t capacity;
	u8 bytes[];
} bv_t;

struct resolve {
	size_t at;
	u8 align;
};

static bv_t *make_bytevector(size_t N)
{
	bv_t *bv     = xmalloc(sizeof(*bv) + N);
	bv->cnt      = 0;
	bv->capacity = N;

	return bv;
}

static bv_t *push_bytevector(bv_t *bv, void *bytes, size_t cnt)
{
	if (bv->capacity - bv->cnt < cnt) {
		bv->capacity = bv->cnt + cnt + 1;
		bv = xrealloc(bv, sizeof(*bv) + bv->capacity);
	}

	memcpy(bv->bytes + bv->cnt, bytes, cnt);

	bv->cnt += cnt;

	return bv;
}

static void push_abs_jump(bv_t **pdisps, bv_t **pilist, bv_t **pdlist, uptr to)
{
	u8 jmp[] = { 0xff, 0x25, 0x00, 0x00, 0x00, 0x00 };
	u32 disp;
	struct resolve resolve;

	disp          = (*pdlist)->cnt;
	resolve.at    = (*pilist)->cnt + 2;
	resolve.align = 4;

	memcpy(jmp + 2, &disp, sizeof(disp));

	*pilist = push_bytevector(*pilist, &jmp, sizeof(jmp));
	*pdlist = push_bytevector(*pdlist, &to, sizeof(to));
	*pdisps = push_bytevector(*pdisps, &resolve, sizeof(resolve));
}

static void push_cond_jump(bv_t **pilist, u8 *opcode, u32 rel)
{
	for (size_t i=0; 0 != opcode[i]; ++i) {
		*pilist = push_bytevector(*pilist, &opcode[i], 1);

	}

	*pilist = push_bytevector(*pilist, &rel, sizeof(rel));
}

static void push_call(bv_t **pdisps, bv_t **pilist, bv_t **pdlist, uptr from, uptr to)
{
	u8 emulate_call[] = {
		/* 2x push rax */
		0x50, 0x50,
		/* movabs from, %rax */
		0x48, 0xb8, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
		/* mov %rax, 0x8(%rsp) */
		0x48, 0x89, 0x44, 0x24, 0x08,
		/* pop %rax */
		0x58
	};

	from += CALL_INSN_SIZE;

	memcpy(emulate_call + 4, &from, sizeof(from));

	*pilist = push_bytevector(*pilist, &emulate_call, sizeof(emulate_call));

	push_abs_jump(pdisps, pilist, pdlist, to);
}

static void push_relative_push(bv_t **pilist, const cs_insn *insn)
{
	u8 emulate_push[] = {

		/* 2x push %rax */
		0x50, 0x50,

		/* movabs PC, %rax */
		0x48, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

		/* mov %rax, 0x8(%rsp) */
		0x48, 0x89, 0x44, 0x24, 0x08,

		/* pop %rax */
		0x58
	};

	uptr pc;

	pc = insn->address + insn->size + insn->detail->x86.disp;

	memcpy(emulate_push + 4, cast(void*, pc), sizeof(pc));

	*pilist = push_bytevector(*pilist, &emulate_push, sizeof(emulate_push));
}

static void push_relative_generic(bv_t **pdisps, bv_t **pilist, bv_t **pdlist,
				  const cs_insn *insn, enum x86_reg free_reg)
{
	u8 buf[MAX_INSN_SIZE];
	u8 push, pop, modrm;
	u32 disp;
	struct resolve resolve;
	u8 new_rm;
	cs_x86 *x86;

	x86 = &insn->detail->x86;

	memcpy(buf, insn->bytes, insn->size);

	switch (free_reg) {
	case X86_REG_RBX:
		new_rm = 0b011;
		push   = 0x53;
		pop    = 0x5b;
		modrm  = 0x1d;
		break;
	case X86_REG_RCX:
		new_rm = 0b001;
		push   = 0x51;
		pop    = 0x59;
		modrm  = 0x0d;
		break;
	case X86_REG_RDI:
		new_rm = 0b111;
		push   = 0x57;
		pop    = 0x5f;
		modrm  = 0x3d;
		break;
	case X86_REG_RDX:
		new_rm = 0b010;
		push   = 0x52;
		pop    = 0x5a;
		modrm  = 0x15;
		break;
	default:
		panic("Logic error on free register for OLX");
		break;
	}

	/* push %r */
	*pilist = push_bytevector(*pilist, &push, sizeof(pop));

	/* mov DISP(%rip), %r */
	ulong next;
	u8 mov[] = {
		0x48, 0x8b, modrm, 0x00, 0x00, 0x00, 0x00
	};

	next           = insn->address + insn->size;
	disp           = (*pdlist)->cnt;
	resolve.at     = (*pilist)->cnt + 3;
	resolve.align  = 4;
	memcpy(mov + 3, &disp, sizeof(disp));
	*pilist = push_bytevector(*pilist, &mov, sizeof(mov));
	*pdlist = push_bytevector(*pdlist, &next, sizeof(next));
	*pdisps = push_bytevector(*pdisps, &resolve, sizeof(resolve));

	/* Do instruction */
	buf[x86->encoding.modrm_offset] = (x86->modrm & ~(0b11000111)) | new_rm | 0b10000000;
	*pilist = push_bytevector(*pilist, buf, insn->size);

	/* pop %r */
	*pilist = push_bytevector(*pilist, &pop, sizeof(pop));
}

static void phase1(cs_insn *insns, size_t insns_cnt,
		   bv_t **pdisps, bv_t **pilist, bv_t **pdlist)
{
	bv_t *disps, *ilist, *dlist;

	disps = make_bytevector(16 * sizeof(size_t));
	ilist = make_bytevector(16);
	dlist = make_bytevector(16);

	for (size_t i=0; i<insns_cnt; ++i) {

		cs_x86 *x86;
		cs_detail *detail;
		bool is_relative_branch;
		bool is_call;
		bool is_jump;
		bool is_ret;

		/* This should not be a problem if correctly initialized. */
		assert(insns[i].detail);

		detail             = insns[i].detail;
		x86                = &detail->x86;
		is_relative_branch = false;
		is_call            = false;
		is_jump            = false;
		is_ret             = false;

		for (size_t gi=0; gi<detail->groups_count; ++gi) {

			switch (detail->groups[gi]) {
			case CS_GRP_JUMP:
				is_jump = true;
				break;

			case CS_GRP_CALL:
				is_call = true;
				break;

			case CS_GRP_RET:
				is_ret = true;
				break;

			case CS_GRP_BRANCH_RELATIVE:
				is_relative_branch = true;
				break;

			default:
			}
		}

		/* Must be the last instruction. */
		if (is_jump || is_call || is_ret) {
			assert(insns_cnt - 1 == i);
		}

		/*
		 * So we have a relative branching here.
		 *
		 * We need to calculate the absolute target and then do an
		 * absolute jump instead.
		 *
		 * Since we're going out of the OLX buffer, this really need to
		 * be the last instruction of the instrumented region.
		 */
		if (is_relative_branch) {

			uptr source;
			uptr target;

			assert(1 == x86->op_count);
			assert(X86_OP_IMM == x86->operands[0].type);

			/* NOTE:  Capstone calculate the target for us.*/
			target = x86->operands[0].imm;
			source = insns[i].address;

			/* We have to emulate the call. */
			if (is_call) {
				push_call(&disps, &ilist, &dlist, source, target);
			} else {

				uptr alternative;

				switch (x86->opcode[0]) {
				case 0xe9:
				case 0xeb:
					goto non_conditional;
				}

				alternative = insns[i].address + insns[i].size;

				push_cond_jump(&ilist, x86->opcode, ABS_JMP_SIZE);
				push_abs_jump(&disps, &ilist, &dlist, alternative);

			non_conditional:
				push_abs_jump(&disps, &ilist, &dlist, target);
			}
		} else {

			int relative_operand;
			enum x86_reg free_reg;

			relative_operand = -1;
			free_reg         = X86_REG_RBX;

			for (size_t opi=0; opi<x86->op_count; ++opi) {

				cs_x86_op *op = &x86->operands[opi];

				switch (op->type) {
				case X86_OP_MEM:

					if (X86_REG_RIP == op->mem.base) {
						relative_operand = opi;
					} else if (free_reg == op->mem.base) {
						++free_reg;
					}

					if (op->mem.segment == free_reg) {
						++free_reg;
					}

					if (op->mem.index == free_reg){
						++free_reg;
					}

					break;

				case X86_OP_REG:
					if (free_reg == op->reg){
						++free_reg;
					}
					break;
				default:
				}
			}

			assert(free_reg < X86_REG_RIP);

			if (relative_operand >= 0) {

				u32 opcode;

				memcpy(&opcode, x86->opcode, sizeof(opcode));

				switch (opcode) {
				case 0xff: /* push DISP(%rip) */
					push_relative_push(&ilist, &insns[i]);
					break;
				default:
					push_relative_generic(&disps, &ilist, &dlist, &insns[i], free_reg);
					break;
				}

			} else {
				ilist = push_bytevector(ilist,
							insns[i].bytes,
							insns[i].size);
			}
		}
	}

	/*
	 * TODO: We dont need this last jump if last instruction is an
	 * inconditional branch.
	 */
	{
		cs_insn *last_insn;

		last_insn = &insns[insns_cnt - 1];

		push_abs_jump(&disps, &ilist, &dlist,
			      last_insn->address + last_insn->size);
	}

	*pdisps = disps;
	*pilist = ilist;
	*pdlist = dlist;
}

static void phase2(bv_t *dispsbv, bv_t *ilist)
{
	size_t cnt;
	struct resolve *resolves;

	cnt      = dispsbv->cnt / sizeof(*resolves);
	resolves = cast(struct resolve *, dispsbv->bytes);

	for (size_t i=0; i<cnt; ++i) {

		u32 disp;
		struct resolve *resolve;

		resolve = &resolves[i];

		memcpy(&disp, ilist->bytes + resolve->at, sizeof(disp));

		disp += (ilist->cnt - (resolve->at + resolve->align));

		memcpy(ilist->bytes + resolve->at, &disp, sizeof(disp));
	}
}

static struct allocator olx_allocator = {
	.default_prot =	PROT_READ | PROT_WRITE | PROT_EXEC,
};

static u8 *merge(bv_t *ilist, bv_t *dlist)
{
	u8 *buf;

	buf = allocator_alloc(&olx_allocator, ilist->cnt + dlist->cnt);

	memcpy(buf, ilist->bytes, ilist->cnt);
	memcpy(buf + ilist->cnt, dlist->bytes, dlist->cnt);

	return buf;
}

uptr make_olx(cs_insn *insns, size_t insns_cnt)
{
	bv_t *displacements;
	bv_t *instruction_list;
	bv_t *data_list;
	u8 *final_buffer;

	phase1(insns, insns_cnt,
	       &displacements,
	       &instruction_list,
	       &data_list);

	phase2(displacements, instruction_list);

	final_buffer = merge(instruction_list, data_list);

	xfree(displacements);
	xfree(instruction_list);
	xfree(data_list);

	return cast(uptr, final_buffer);
}

void drop_olx(uptr buf)
{
	allocator_free(&olx_allocator, cast(void*, buf), 0x00);
}

void drop_all_olx_buffers(void)
{
	allocator_drop_all(&olx_allocator);
}
