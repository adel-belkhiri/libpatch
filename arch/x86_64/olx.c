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
		      u8 opcode, uptr target, uptr alternative)
{
	u8 loop[] = { 0x00, ABS_JMP_SIZE };

	loop[0] = opcode;

	*pilist = push_bytevector(*pilist, &loop, sizeof(loop));
}

static void push_cond_jump(bv_t **pilist, cs_x86 *x86, s32 rel)
{
	for (size_t i=0; i<x86->encoding.imm_offset; ++i) {
		*pilist = push_bytevector(*pilist, &x86->opcode[i], 1);
	}

	*pilist = push_bytevector(*pilist, &rel, x86->encoding.imm_size);
}

static void push_call(bv_t **pdisps, bv_t **pilist, bv_t **pdlist,
		      uptr from, uptr to)
{
	u8 emulate_call[] = {
		/* push %rax         */ 0x50,
		/* movabs from, %rax */ 0x48, 0xb8, -1, -1, -1, -1, -1, -1, -1, -1,
		/* xchg %rax, (%rsp) */ 0x48, 0x87, 0x04, 0x24,
	};

	from += CALL_INSN_SIZE;

	memcpy(emulate_call + 3, &from, sizeof(from));

	*pilist = push_bytevector(*pilist, &emulate_call, sizeof(emulate_call));

	push_abs_jump(pdisps, pilist, pdlist, to);
}

static void push_rip_jmp(bv_t **pilist, const cs_insn *insn)
{
	u8 emulate_jmp[] = {
		/* lea -0x80(%rsp), %rsp    */ 0x48, 0x8d, 0x64, 0x24, 0x80,
		/* push %rax                */ 0x50,
		/* movabs RIP + DISP, %rax  */ 0x48, 0xb8, -1, -1, -1, -1, -1, -1, -1, -1,
		/* mov (%rax), %rax         */ 0x48, 0x8b, 0x00,
		/* xchg %rax, (%rsp)        */ 0x48, 0x87, 0x04, 0x24,
		/* ret $0x80                */ 0xc2, 0x80, 0x00,
	};

	uptr rip_disp;

	rip_disp = insn->address + insn->size + insn->detail->x86.disp;

	memcpy(emulate_jmp + 8, &rip_disp, sizeof(rip_disp));

	*pilist = push_bytevector(*pilist, &emulate_jmp, sizeof(emulate_jmp));
}

static void push_rip_call(bv_t **pilist, const cs_insn *insn)
{
	u8 emulate_call[] = {
		/* push %rax              */ 0x50,
		/* mov %rax, -0x80(%rsp)  */ 0x48, 0x89, 0x44, 0x24, 0x80,
		/* movabs RIP, %rax       */ 0x48, 0xb8, -1, -1, -1, -1, -1, -1, -1, -1,
		/* mov %rax, (%rsp)       */ 0x48, 0x89, 0x04, 0x24,
		/* mov DISP(%rax), %rax   */ 0x48, 0x8b, 0x80, -1, -1, -1, -1,
		/* xchg %rax, -0x80(%rsp) */ 0x48, 0x87, 0x44, 0x24, 0x80,
		/* jmp *-0x80(%rsp)       */ 0xff, 0x64, 0x24, 0x80,
	};

	uptr pc, disp;

	pc   = insn->address + insn->size;
	disp = insn->detail->x86.disp;

	memcpy(emulate_call + 8, &pc, sizeof(pc));
	memcpy(emulate_call + 23, &disp, sizeof(disp));

	*pilist = push_bytevector(*pilist, &emulate_call, sizeof(emulate_call));
}

static void push_rip_push(bv_t **pilist, const cs_insn *insn)
{
	u8 emulate_push[] = {
		/* push %rax         */ 0x50,
		/* movabs RIP, %rax  */ 0x48, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		/* mov (%rax), %rax  */ 0x48, 0x8b, 0x00,
		/* xchg %rax, (%rsp) */ 0x48, 0x87, 0x04, 0x24,
	};

	uptr pc;

	pc = insn->address + insn->size + insn->detail->x86.disp;

	memcpy(emulate_push + 3, &pc, sizeof(pc));

	*pilist = push_bytevector(*pilist, &emulate_push, sizeof(emulate_push));
}

static void push_rip_generic(bv_t **pilist, const cs_insn *insn, enum x86_reg free_reg)
{
	u8 buf[MAX_INSN_SIZE];
	u8 new_rm, mov, dest;
	uptr rip;
	cs_x86 *x86;

	x86 = &insn->detail->x86;
	rip = insn->address + insn->size;

	memcpy(buf, insn->bytes, insn->size);

	switch (free_reg) {
	case X86_REG_RBX:
		new_rm = 0b011;
		mov    = 0x5c;
		dest   = 0xbb;
		break;
	case X86_REG_RCX:
		new_rm = 0b001;
		mov    = 0x4c;
		dest   = 0xb9;
		break;
	case X86_REG_RDI:
		new_rm = 0b111;
		mov    = 0x7c;
		dest   = 0xbf;
		break;
	case X86_REG_RDX:
		new_rm = 0b010;
		mov    = 0x54;
		dest   = 0xba;
		break;
	default:
		/* FIXME: Maybe add more registers? */
		panic("Logic error on free register for OLX");
		break;
	}


	u8 push_rsp[] = {
		/* push -0x8(%rsp) */ 0xff, 0x74, 0x24, 0xf8,
	};
	*pilist = push_bytevector(*pilist, &push_rsp, sizeof(push_rsp));

	u8 mov_R[] = {
		/* mov R, -0x80(%rsp) */ 0x48, 0x89, mov, 0x24, 0x80,
	};
	*pilist = push_bytevector(*pilist, &mov_R, sizeof(mov_R));

	/* movabs $RIP, R */
	u8 movabs[] = {
		0x48, dest, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
	};
	memcpy(movabs + 2, &rip, sizeof(rip));
	*pilist = push_bytevector(*pilist, &movabs, sizeof(movabs));

	/* Do instruction */
	buf[x86->encoding.modrm_offset] = (x86->modrm & ~(0b11000111)) | new_rm | 0b10000000;
	*pilist = push_bytevector(*pilist, buf, insn->size);

	u8 R_mov[] = {
		/* mov -0x80(%rsp), R */ 0x48, 0x8b, mov, 0x24, 0x80,
	};
	*pilist = push_bytevector(*pilist, &R_mov, sizeof(R_mov));

	u8 pop[] = {
		/* pop -0x8(%rsp) */ 0x8f, 0x44, 0x24, 0xf8,
	};
	*pilist = push_bytevector(*pilist, &pop, sizeof(pop));
}

static void ensure_no_rsp(cs_regs regs, u8 count)
{
	for (size_t i=0; i<count; ++i) {
		if (X86_REG_RSP == regs[i]) {
			panic("False assumption");
		}
	}
}

static void phase1(cs_insn *insns, size_t insns_cnt, uptr k,
		   u16 *offsets,
		   bv_t **pdisps, bv_t **pilist, bv_t **pdlist)
{
	bv_t *disps, *ilist, *dlist;

	disps = make_bytevector(16 * sizeof(size_t));
	ilist = make_bytevector(16);
	dlist = make_bytevector(16);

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
			uptr alternative;

			assert(1 == x86->op_count);
			assert(X86_OP_IMM == x86->operands[0].type);

			/* NOTE:  Capstone calculate the target for us.*/
			target = x86->operands[0].imm;
			source = insn->address;

			/* We have to emulate the call. */
			if (is_call) {
				push_call(&disps, &ilist, &dlist, source, target);
				continue;
			}

			alternative = insn->address + insn->size;

			switch (x86->opcode[0]) {
			case 0xe9:
			case 0xeb:
				goto non_conditional;
			case 0xe0: /* loops */
			case 0xe1:
			case 0xe2:
			case 0xe3:
				push_loop(&disps, &ilist, &dlist, x86->opcode[0], target, k);
				break;
			default: /* conditionals */
				push_cond_jump(&ilist, x86, ABS_JMP_SIZE);
				break;
			}

			push_abs_jump(&disps, &ilist, &dlist, alternative);

		non_conditional:
			push_abs_jump(&disps, &ilist, &dlist, target);
		} else {

			patch_err err;
			cs_regs	regs_read, regs_write;
			u8 read_count, write_count;
			enum x86_reg free_reg;
			u8 rip_access;

			err = regs_access(insn,
					  regs_read, &read_count,
					  regs_write, &write_count);

			if (PATCH_OK != err) {
				/* FIXME */
				panic("Disassembler error");
			}

			free_reg   = X86_REG_RBX;
			rip_access = CS_AC_INVALID;


			for (size_t ri=0; ri<read_count; ++ri) {

				if (X86_REG_RIP == regs_read[ri]) {
					assert(CS_AC_INVALID == rip_access);
					rip_access = CS_AC_READ;
				}

				else if (free_reg == regs_read[ri]) {
					++free_reg;
				}
			}

			for (size_t wi=0; wi<write_count; ++wi) {
				if (X86_REG_RIP == regs_write[wi]) {
					assert(CS_AC_INVALID == rip_access);
					rip_access = CS_AC_WRITE;
				} else if (free_reg == regs_write[wi]) {
					++free_reg;
				}
			}

			assert(free_reg < X86_REG_RIP);

			switch (rip_access) {
			case CS_AC_INVALID:
				ilist = push_bytevector(ilist,
							insn->bytes,
							insn->size);
				break;
			case CS_AC_READ:
				switch (insn->id) {
				case X86_INS_PUSH: /* push DISP(%rip) */
					push_rip_push(&ilist, insn);
					break;
				case X86_INS_JMP: /* jmp DISP(%rip) */
					push_rip_jmp(&ilist, insn);
					break;
				case X86_INS_CALL: /* call DISP(%rip) */
					push_rip_call(&ilist, insn);
					break;
				default:
					goto do_generic;
				}
				break;
			case CS_AC_WRITE:
			do_generic:
				ensure_no_rsp(regs_read, read_count);
				ensure_no_rsp(regs_write, write_count);
				push_rip_generic(&ilist, insn, free_reg);
				break;
			}
		}
	}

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

	phase1(insns, insns_cnt, k,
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
