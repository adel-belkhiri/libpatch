/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include "core/internal.h"
#include "mem/alloc.h"
#include "utils/bv.h"

struct resolve {
	size_t at;
	u8 align;
};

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

static void push_loop(bv_t **pdisps, bv_t **pilist, bv_t **pdlist,
		      u8 opcode, uptr target, uptr k)
{
	u8 popf = 0x9d;
	u8 dec_rcx[] = { 0x48, 0x8d, 0x49, 0xff }; /* lea -0x1(%rcx), %rcx */
	u8 je[] = { 0x74, 0x6 };		   /* je 0x6 */
	u8 jne[] = { 0x75, 0x6 };                  /* jne 0x6 */
	u8 jz_or_jnz;

	/* jrcxz */
	if (0xe3 == opcode) {
		jz_or_jnz = 0x75; /* jnz */
		goto skip_loop;
	}

	jz_or_jnz = 0x74; 	/*jz */

	*pilist = push_bytevector(*pilist, &dec_rcx, sizeof(dec_rcx));

	switch (opcode) {
	case 0xe0:		/* loopne */
		*pilist = push_bytevector(*pilist, &jne, sizeof(jne));
		break;
	case 0xe1:		/* loope */
		*pilist = push_bytevector(*pilist, &je, sizeof(je));
		break;
	default:
		goto skip_k;

	}

	push_abs_jump(pdisps, pilist, pdlist, k);

skip_loop:
skip_k: { }

	u8 simulate_loop[] = {

		/* pushf */
		0x9c,

		/* test %rcx, %rcx */
		0x48, 0x85, 0xc9,

		/* jz|jnz 0x7 */
		jz_or_jnz, 0x7,

		popf,
	};


	*pilist = push_bytevector(*pilist, &simulate_loop, sizeof(simulate_loop));

	/* Take the target. */
	push_abs_jump(pdisps, pilist, pdlist, target);

	/* Restore flags in every branches. */
	*pilist = push_bytevector(*pilist, &popf, 1);
}

static void push_cond_jump(bv_t **pilist, cs_x86 *x86, s32 rel)
{
	for (size_t i=0; i<x86->encoding.imm_offset; ++i) {
		*pilist = push_bytevector(*pilist, &x86->opcode[i], 1);
	}

	*pilist = push_bytevector(*pilist, &rel, x86->encoding.imm_size);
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

/*
 * We want to emulate jmp *DISP(%rip).
 *
 * Do to this, save the value at DISP(%rip) into the stack and execute a RET.
 * This might be problematic with a shadow stack ..
 *
 */
static void push_relative_jmp(bv_t **pilist, const cs_insn *insn)
{
	u8 emulate_jmp[] = {
		/* push %rax              */ 0x50,
		/* push %rax              */ 0x50,
		/* movabs PC + DISP, %rax */ 0x48, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		/* mov (%rax), %rax       */ 0x48, 0x8b, 0x00,
		/* mov %rax, 0x8(%rsp)    */ 0x48, 0x89, 0x44, 0x24, 0x08,
		/* pop %rax               */ 0x58,
		/* ret                    */ 0xc3,
	};

	uptr pc_disp;

	pc_disp = insn->address + insn->size + insn->detail->x86.disp;

	memcpy(emulate_jmp + 4, &pc_disp, sizeof(pc_disp));

	*pilist = push_bytevector(*pilist, &emulate_jmp, sizeof(emulate_jmp));
}

/*
 * Same as push_relative_jmp, but keep PC on stack.
 */
static void push_relative_call(bv_t **pilist, const cs_insn *insn)
{
	u8 emulate_call[] = {
		/* push %rax              */ 0x50,
		/* push %rax              */ 0x50,
		/* push %rax              */ 0x50,
		/* movabs PC + DISP, %rax */ 0x48, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		/* mov (%rax), %rax       */ 0x48, 0x8b, 0x00,
		/* mov %rax, 0x8(%rsp)    */ 0x48, 0x89, 0x44, 0x24, 0x08,
		/* movabs PC, %rax        */ 0x48, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		/* mov %rax, 0x10(%rsp)   */ 0x48, 0x89, 0x44, 0x24, 0x10,
		/* pop %rax               */ 0x58,
		/* ret                    */ 0xc3,
	};

	uptr pc, pc_disp;

	pc      = insn->address + insn->size;
	pc_disp = pc + insn->detail->x86.disp;

	memcpy(emulate_call + 5, &pc_disp, sizeof(pc_disp));
	memcpy(emulate_call + 23, &pc, sizeof(pc));

	*pilist = push_bytevector(*pilist, &emulate_call, sizeof(emulate_call));
}

static void push_relative_push(bv_t **pilist, const cs_insn *insn)
{
	u8 emulate_push[] = {

		/* 2x push %rax */
		0x50, 0x50,

		/* movabs PC, %rax */
		0x48, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

		/* mov (%rax), %rax */
		0x48, 0x8b, 0x00,

		/* mov %rax, 0x8(%rsp) */
		0x48, 0x89, 0x44, 0x24, 0x08,

		/* pop %rax */
		0x58
	};

	uptr pc;

	pc = insn->address + insn->size + insn->detail->x86.disp;

	memcpy(emulate_push + 4, &pc, sizeof(pc));

	*pilist = push_bytevector(*pilist, &emulate_push, sizeof(emulate_push));
}

static void push_relative_generic(bv_t **pilist, const cs_insn *insn, enum x86_reg free_reg)
{
	u8 buf[MAX_INSN_SIZE];
	u8 push, pop, dest;
	u8 new_rm;
	uptr rip;
	cs_x86 *x86;

	x86 = &insn->detail->x86;
	rip = insn->address + insn->size;

	memcpy(buf, insn->bytes, insn->size);

	switch (free_reg) {
	case X86_REG_RBX:
		new_rm = 0b011;
		push   = 0x53;
		pop    = 0x5b;
		dest   = 0xbb;
		break;
	case X86_REG_RCX:
		new_rm = 0b001;
		push   = 0x51;
		pop    = 0x59;
		dest   = 0xb9;
		break;
	case X86_REG_RDI:
		new_rm = 0b111;
		push   = 0x57;
		pop    = 0x5f;
		dest   = 0xbf;
		break;
	case X86_REG_RDX:
		new_rm = 0b010;
		push   = 0x52;
		pop    = 0x5a;
		dest   = 0xba;
		break;
	default:
		/* FIXME: Maybe add more registers? */
		panic("Logic error on free register for OLX");
		break;
	}

	/* push %r */
	*pilist = push_bytevector(*pilist, &push, sizeof(pop));

	/* movabs $RIP, %r */
	u8 movabs[] = {
		0x48, dest, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
	};

	memcpy(movabs + 2, &rip, sizeof(rip));
	*pilist = push_bytevector(*pilist, &movabs, sizeof(movabs));

	/* Do instruction */
	buf[x86->encoding.modrm_offset] = (x86->modrm & ~(0b11000111)) | new_rm | 0b10000000;
	*pilist = push_bytevector(*pilist, buf, insn->size);

	/* pop %r */
	*pilist = push_bytevector(*pilist, &pop, sizeof(pop));
}

static void restore_redzone(bv_t **pilist)
{
	u8 lea[] = {
		/* lea 0x128(%rsp), %rsp */
		0x48, 0x8d, 0xa4, 0x24, 0x80, 0x00, 0x00, 0x00
	};

	*pilist = push_bytevector(*pilist, &lea, sizeof(lea));
}

static void pop_rdi(bv_t **pilist)
{
	u8 pop[] = {
		0x5f
	};

	*pilist = push_bytevector(*pilist, &pop, sizeof(pop));
}

static void phase1(bool redzone_skipped,
		   cs_insn *insns, size_t insns_cnt, uptr k,
		   u16 *offsets,
		   bv_t **pdisps, bv_t **pilist, bv_t **pdlist)
{
	bv_t *disps, *ilist, *dlist;

	disps = make_bytevector(16 * sizeof(size_t));
	ilist = make_bytevector(16);
	dlist = make_bytevector(16);

	pop_rdi(&ilist);

	if (redzone_skipped) {
		restore_redzone(&ilist);
	}

	for (size_t i=0; i<insns_cnt; ++i) {

		cs_insn   *insn;
		cs_detail *detail;
		cs_x86    *x86;

		bool is_relative_branch;
		bool is_call;
		bool is_jump;
		bool is_ret;

		(void)is_jump;
		(void)is_ret;

		/* This should not be a problem if correctly initialized. */
		assert(insns[i].detail);

		offsets[i] = ilist->cnt;

		insn               = &insns[i];
		detail             = insn->detail;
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
				break;
			}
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
			source = insn->address;

			/* We have to emulate the call. */
			if (is_call) {
				push_call(&disps, &ilist, &dlist, source, target);
			} else {

				uptr alternative;

				switch (x86->opcode[0]) {
				case 0xe9:
				case 0xeb:
					goto non_conditional;
				case 0xe0:
				case 0xe1:
				case 0xe2:
				case 0xe3:
					push_loop(&disps, &ilist, &dlist, x86->opcode[0], target, k);
					continue;
				}

				alternative = insn->address + insn->size;

				push_cond_jump(&ilist, x86, ABS_JMP_SIZE);
				push_abs_jump(&disps, &ilist, &dlist, alternative);

			non_conditional:
				push_abs_jump(&disps, &ilist, &dlist, target);
			}
		} else {

			int relative_operand;
			enum x86_reg free_reg;

			relative_operand = -1;
			free_reg         = X86_REG_RBX;

			/* Check operands. */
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
					break;
				}
			}

			/* Check implicites. */
			for (size_t ri=0; ri<detail->regs_read_count; ++ri) {
				if (detail->regs_read[ri] == free_reg) {
					++free_reg;
				}
			}

			for (size_t wi=0; wi<detail->regs_write_count; ++wi) {
				if (detail->regs_write[wi] == free_reg) {
					++free_reg;
				}
			}

			assert(free_reg < X86_REG_RIP);

			if (relative_operand >= 0) {

				switch (insn->id) {
				case X86_INS_PUSH: /* push DISP(%rip) */
					push_relative_push(&ilist, insn);
					break;
				case X86_INS_JMP: /* jmp DISP(%rip) */
					push_relative_jmp(&ilist, insn);
					break;
				case X86_INS_CALL: /* call DISP(%rip) */
					push_relative_call(&ilist, insn);
					break;
				default:
					push_relative_generic(&ilist, insn, free_reg);
					break;
				}

			} else {
				ilist = push_bytevector(ilist,
							insn->bytes,
							insn->size);
			}
		}
	}

	/*
	 * TODO: We dont need this last jump if last instruction is an
	 * inconditional branch.
	 */
	push_abs_jump(&disps, &ilist, &dlist, k);


	*pdisps = disps;
	*pilist = ilist;
	*pdlist = dlist;
}

static void phase2(bv_t *dispsbv, bv_t *ilist)
{
	size_t cnt;
	struct resolve *resolves;

	/* Double cast to avoid -Wcast-align */
	resolves = cast(struct resolve *, cast(void*, dispsbv->bytes));
	cnt      = dispsbv->cnt / sizeof(*resolves);

	for (size_t i=0; i<cnt; ++i) {

		u32 disp;
		struct resolve *resolve;

		resolve = &resolves[i];

		memcpy(&disp, ilist->bytes + resolve->at, sizeof(disp));

		disp += (ilist->cnt - (resolve->at + resolve->align));

		memcpy(ilist->bytes + resolve->at, &disp, sizeof(disp));
	}
}

static void merge(bv_t *ilist, bv_t *dlist, struct region *olx)
{
	u8 *buf;
	size_t size, padding;

	size    = ilist->cnt + dlist->cnt;
	padding = pow2_padding(size, cache_l1_size);

	size += padding;

	olx->begin = cast(uptr, make_olx_buffer(&size));
	olx->size  = size;

	buf = cast(u8*, olx->begin);

	memcpy(buf, ilist->bytes, ilist->cnt);
	memcpy(buf + ilist->cnt, dlist->bytes, dlist->cnt);
	memset(buf + ilist->cnt + dlist->cnt, 0xcc, padding);
}

void make_olx(bool redzone_skipped,
	      cs_insn *insns, size_t insns_cnt, uptr k,
	      u16 *offsets,
	      struct region *olx)
{
	bv_t *displacements;
	bv_t *instruction_list;
	bv_t *data_list;

	phase1(redzone_skipped,
	       insns, insns_cnt, k,
	       offsets,
	       &displacements,
	       &instruction_list,
	       &data_list);

	phase2(displacements, instruction_list);

	merge(instruction_list, data_list, olx);

	xfree(displacements);
	xfree(instruction_list);
	xfree(data_list);
}

