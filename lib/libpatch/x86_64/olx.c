/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include <capstone.h>

#include <libpatch/patch.h>

#include "arch/const.h"
#include "arch/olx.h"
#include "core/disasm.h"
#include "core/olx.h"
#include "utils/alloc.h"
#include "utils/bv.h"

typedef bool free_set[X86_REG_RDX - X86_REG_RAX + 1];
#define MAX_FREE_REGS (X86_REG_RDX - X86_REG_RAX + 1)

#define JMP8_SIZE 2

struct resolve {
	size_t at;
	u32 disp;
	u8 align;
};

static void push_rel8_jump(bv_t *ilist, s8 offset)
{
	s8 jmp[] = {
		0xeb, offset,
	};

	push_bytevector(ilist, &jmp, array_size(jmp));
}

static void push_abs_call(bv_t *disps, bv_t *ilist, bv_t *dlist, uptr to)
{
	u8 call[] = { 0xff, 0x15, -1, -1, -1, -1 };
	struct resolve resolve;

	resolve.at    = ilist->size + 2;
	resolve.disp  = dlist->size;
	resolve.align = 4;

	push_bytevector(ilist, &call, sizeof(call));
	push_bytevector(dlist, &to, sizeof(to));
	push_bytevector(disps, &resolve, sizeof(resolve));
}

static void push_abs_jump(bv_t *disps, bv_t *ilist, bv_t *dlist, uptr to)
{
	u8 jmp[] = { 0xff, 0x25, -1, -1, -1, -1 };
	struct resolve resolve;

	resolve.at    = ilist->size + 2;
	resolve.disp  = dlist->size;
	resolve.align = 4;

	push_bytevector(ilist, &jmp, sizeof(jmp));
	push_bytevector(dlist, &to, sizeof(to));
	push_bytevector(disps, &resolve, sizeof(resolve));
}

static void push_loop(bv_t *disps, bv_t *ilist, bv_t *dlist, u8 opcode, uptr target)
{
	u8 loop[] = { 0x00, JMP8_SIZE };

	loop[0] = opcode;

	push_bytevector(ilist, &loop, sizeof(loop));
	push_rel8_jump(ilist, ABS_JMP_SIZE);
	push_abs_jump(disps, ilist, dlist, target);
}

static void push_cond_jump(bv_t *ilist, cs_x86 *x86, s32 rel)
{
	s8 rel_short;

	for (size_t i=0; i<x86->encoding.imm_offset; ++i) {
		push_bytevector(ilist, &x86->opcode[i], 1);
	}

	switch (x86->encoding.imm_size) {
	case 4:
		push_bytevector(ilist, &rel, sizeof(s32));
		break;
	case 1:
		rel_short = rel;
		push_bytevector(ilist, &rel_short, sizeof(s8));
		break;
	default:
		panic("wrong immediate size of conditional jump");
	}
}

static void push_call(bv_t *disps, bv_t *ilist, bv_t *dlist,
		      uptr from, uptr to)
{
	u8 emulate_call[] = {
		/* push %rax         */ 0x50,
		/* movabs from, %rax */ 0x48, 0xb8, -1, -1, -1, -1, -1, -1, -1, -1,
		/* xchg %rax, (%rsp) */ 0x48, 0x87, 0x04, 0x24,
	};

	from += CALL_INSN_SIZE;

	memcpy(emulate_call + 3, &from, sizeof(from));

	push_bytevector(ilist, &emulate_call, sizeof(emulate_call));

	push_abs_jump(disps, ilist, dlist, to);
}

static void push_rip_jmp(bv_t *ilist, const cs_insn *insn)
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

	push_bytevector(ilist, &emulate_jmp, sizeof(emulate_jmp));
}

static void push_rip_call(bv_t *ilist, const cs_insn *insn)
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

	uptr pc;
	u32 disp;

	pc   = insn->address + insn->size;
	disp = insn->detail->x86.disp;

	memcpy(emulate_call + 8, &pc, sizeof(pc));
	memcpy(emulate_call + 23, &disp, sizeof(disp));

	push_bytevector(ilist, &emulate_call, sizeof(emulate_call));
}

static void push_rip_push(bv_t *ilist, const cs_insn *insn)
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

	push_bytevector(ilist, &emulate_push, sizeof(emulate_push));
}

#define MODRM_MOD_MASK 0b11000000
#define MODRM_REG_MASK 0b00111000
#define MODRM_RM_MASK  0b00000111

#define MODRM_MOD_SHIFT(N) (N << 6)
#define MODRM_REG_SHIFT(N) (N << 3)
#define MODRM_RM_SHIFT(N)  (N << 0)

#define MOD_RM_DISP32 0b10

static void push_rip_read_rsp(bv_t *ilist, const cs_insn *insn, const free_set regs_free)
{
	u8 buf[ARCH_MAX_INSN_SIZE];
	u8 rm_r1, push_r1, pop_r1, dst_r1;
	u8 rm_r2, push_r2, pop_r2, dst_r2;
	uptr rip;
	cs_x86 *x86;
	enum x86_reg r1;	/* Replace %rip */
	enum x86_reg r2;	/* Replace %rsp */
	size_t i;

	x86 = &insn->detail->x86;
	rip = insn->address + insn->size;

	/* RIP + disp32 */
	assert(0b00 == (x86->modrm & MODRM_MOD_MASK));
	assert(0b101 == (x86->modrm & MODRM_RM_MASK));

	r1 = X86_REG_RIP;
	for (i=0; i<MAX_FREE_REGS; ++i) {
		if (regs_free[i]) {
			r1 = X86_REG_RAX + i;
			++i;
			break;
		}
	}

	r2 = X86_REG_RSP;
	for (; i<MAX_FREE_REGS; ++i) {
		if (regs_free[i]) {
			r2 = X86_REG_RAX + i;
			break;
		}
	}

	assert(r1 != r2);

	switch (r1) {
	case X86_REG_RAX:
		rm_r1   = 0b000;
		push_r1 = 0x50;
		pop_r1  = 0x58;
		dst_r1  = 0xb8;
		break;
	case X86_REG_RBP:
		rm_r1   = 0b101;
		push_r1 = 0x55;
		pop_r1  = 0x5d;
		dst_r1  = 0xbd;
		break;
	case X86_REG_RBX:
		rm_r1   = 0b011;
		push_r1 = 0x53;
		pop_r1  = 0x5b;
		dst_r1  = 0xbb;
		break;
	case X86_REG_RCX:
		rm_r1   = 0b001;
		push_r1 = 0x51;
		pop_r1  = 0x59;
		dst_r1  = 0xb9;
		break;
	case X86_REG_RDI:
		rm_r1   = 0b111;
		push_r1 = 0x57;
		pop_r1  = 0x5f;
		dst_r1  = 0xbf;
		break;
	case X86_REG_RDX:
		rm_r1   = 0b010;
		push_r1 = 0x52;
		pop_r1  = 0x5a;
		dst_r1  = 0xba;
		break;
	default:
		panic("Logic error");
	}

	switch (r2) {
	case X86_REG_RAX:
		rm_r2   = 0b000;
		push_r2 = 0x50;
		pop_r2  = 0x58;
		dst_r2  = 0x84;
		break;
	case X86_REG_RBP:
		rm_r2   = 0b101;
		push_r2 = 0x55;
		pop_r2  = 0x5d;
		dst_r2  = 0xac;
		break;
	case X86_REG_RBX:
		rm_r2   = 0b011;
		push_r2 = 0x53;
		pop_r2  = 0x5b;
		dst_r2  = 0x9c;
		break;
	case X86_REG_RCX:
		rm_r2   = 0b001;
		push_r2 = 0x51;
		pop_r2  = 0x59;
		dst_r2  = 0x8c;
		break;
	case X86_REG_RDI:
		rm_r2   = 0b111;
		push_r2 = 0x57;
		pop_r2  = 0x5f;
		dst_r2  = 0xbc;
		break;
	case X86_REG_RDX:
		rm_r2   = 0b010;
		push_r2 = 0x52;
		pop_r2  = 0x5a;
		dst_r2  = 0x94;
		break;
	default:
		panic("Logic error");
	}

	u8 skip_redzone[] = {
		/* lea -0x80(%rsp), %rsp */ 0x48, 0x8d, 0x64, 0x24, 0x80,
	};
	push_bytevector(ilist, &skip_redzone, sizeof(skip_redzone));

	/* push R1 */
	push_bytevector(ilist, &push_r1, sizeof(push_r1));

	/* push R2 */
	push_bytevector(ilist, &push_r2, sizeof(push_r2));

	u8 movabs_r1[] = {
		/* movabs $RIP, R1 */ 0x48, dst_r1, -1, -1, -1, -1, -1, -1, -1, -1,
	};
	memcpy(movabs_r1 + 2, &rip, sizeof(rip));
	push_bytevector(ilist, &movabs_r1, sizeof(movabs_r1));

	u8 lea_r2[] = {
		/* lea 0x90(%rsp), R2 */ 0x48, 0x8d, dst_r2, 0x24, 0x90, 0x00, 0x00, 0x00,
	};
	push_bytevector(ilist, &lea_r2, sizeof(lea_r2));

	/* Encode new modrm byte r/m + disp32 */
	memcpy(buf, insn->bytes, insn->size);
	buf[x86->encoding.modrm_offset] = (MODRM_MOD_SHIFT(MOD_RM_DISP32) |
					   MODRM_REG_SHIFT(rm_r2) |
					   MODRM_RM_SHIFT(rm_r1));

	/* Do instruction */
	push_bytevector(ilist, buf, insn->size);

	/* pop R2 */
	push_bytevector(ilist, &pop_r2, sizeof(pop_r2));

	/* pop R1 */
	push_bytevector(ilist, &pop_r1, sizeof(pop_r1));

	u8 restore_redzone[] = {
		/* lea 0x80(%rsp), %rsp */ 0x48, 0x8d, 0xa4, 0x24, 0x80, 0x00, 0x00, 0x00,
	};
	push_bytevector(ilist, &restore_redzone, sizeof(restore_redzone));
}

static void push_rip_generic(bv_t *ilist, const cs_insn *insn, const free_set regs_free)
{
	u8 buf[ARCH_MAX_INSN_SIZE];
	u8 rm, mov, dst;
	uptr rip;
	cs_x86 *x86;
	enum x86_reg free_reg;

	x86 = &insn->detail->x86;
	rip = insn->address + insn->size;

	/* RIP + disp32 */
	assert(0b00 == (x86->modrm & MODRM_MOD_MASK));
	assert(0b101 == (x86->modrm & MODRM_RM_MASK));

	memcpy(buf, insn->bytes, insn->size);

	free_reg = X86_REG_RIP;
	for (size_t i=0; i<MAX_FREE_REGS; ++i) {
		if (regs_free[i]) {
			free_reg = X86_REG_RAX + i;
			break;
		}
	}

	switch (free_reg) {
	case X86_REG_RAX:
		rm  = 0b000;
		mov = 0x44;
		dst = 0xb8;
		break;
	case X86_REG_RBP:
		rm  = 0b101;
		mov = 0x6c;
		dst = 0xbd;
		break;
	case X86_REG_RBX:
		rm  = 0b011;
		mov = 0x5c;
		dst = 0xbb;
		break;
	case X86_REG_RCX:
		rm  = 0b001;
		mov = 0x4c;
		dst = 0xb9;
		break;
	case X86_REG_RDI:
		rm  = 0b111;
		mov = 0x7c;
		dst = 0xbf;
		break;
	case X86_REG_RDX:
		rm  = 0b010;
		mov = 0x54;
		dst = 0xba;
		break;
	default:
		panic("Logic error");
	}

	u8 push_rsp[] = {
		/* push -0x8(%rsp) */ 0xff, 0x74, 0x24, 0xf8,
	};
	push_bytevector(ilist, &push_rsp, sizeof(push_rsp));

	u8 mov_R[] = {
		/* mov R, -0x80(%rsp) */ 0x48, 0x89, mov, 0x24, 0x80,
	};
	push_bytevector(ilist, &mov_R, sizeof(mov_R));

	/* movabs $RIP, R */
	u8 movabs[] = {
		0x48, dst, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
	};
	memcpy(movabs + 2, &rip, sizeof(rip));
	push_bytevector(ilist, &movabs, sizeof(movabs));


	/* Encode new modrm byte r/m + disp32 */
	buf[x86->encoding.modrm_offset] = (MODRM_MOD_SHIFT(MOD_RM_DISP32) |
					   (x86->modrm & MODRM_REG_MASK)  |
					   rm);

        /* Do instruction */
	push_bytevector(ilist, buf, insn->size);

	u8 R_mov[] = {
		/* mov -0x80(%rsp), R */ 0x48, 0x8b, mov, 0x24, 0x80,
	};
	push_bytevector(ilist, &R_mov, sizeof(R_mov));

	u8 pop[] = {
		/* pop -0x8(%rsp) */ 0x8f, 0x44, 0x24, 0xf8,
	};
	push_bytevector(ilist, &pop, sizeof(pop));
}

static void ensure_at_least_free(const free_set regs_free, size_t cnt)
{
	size_t total;

	total = 0;
	for (size_t i=0; i<MAX_FREE_REGS; ++i) {
		total += regs_free[i] ? 1 : 0;
	}

	(void) cnt;
	(void) total;
	assert(total >= cnt);
}

static void phase1(cs_insn *insns, size_t insns_cnt, uptr continuation,
		   u16 *offsets,
		   bv_t *disps, bv_t *ilist, bv_t *dlist,
		   const struct probe_descriptor *olx_descriptor)
{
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

		offsets[i] = ilist->size;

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
				push_call(disps, ilist, dlist, source, target);
				continue;
			}

			switch (x86->opcode[0]) {
			case 0xe9:
			case 0xeb:
				push_abs_jump(disps, ilist, dlist, target);
				break;
			case 0xe0: /* loops */
			case 0xe1:
			case 0xe2:
			case 0xe3:
				push_loop(disps, ilist, dlist,
					  x86->opcode[0], target);
				break;
			default: /* conditionals */
				push_cond_jump(ilist, x86, JMP8_SIZE);
				push_rel8_jump(ilist, ABS_JMP_SIZE);
				push_abs_jump(disps, ilist, dlist, target);
				break;
			}

		} else {

			patch_status err;
			cs_regs	regs_read, regs_write;
			free_set regs_free;
			u8 read_count, write_count;
			u8 rip_access;
			u8 rsp_access;

			err = regs_access(insn,
					  regs_read, &read_count,
					  regs_write, &write_count);

			if (PATCH_OK != err) {
				/* FIXME */
				panic("Disassembler error");
			}

			for (size_t r=0; r<MAX_FREE_REGS; ++r) {
				regs_free[r] = true;
			}

			rip_access = CS_AC_INVALID;
			rsp_access = CS_AC_INVALID;

			for (size_t ri=0; ri<read_count; ++ri) {

				u16 reg = regs_read[ri];

				switch (reg) {
				case X86_REG_IP: /* fall throught */
				case X86_REG_EIP:
				case X86_REG_RIP:
					assert(CS_AC_INVALID == rip_access);
					rip_access = CS_AC_READ;
					break;
				case X86_REG_SPL: /* fall throught */
				case X86_REG_SP:  /* fall throught */
				case X86_REG_ESP: /* fall throught */
				case X86_REG_RSP:
					rsp_access = CS_AC_READ;
					break;
				case X86_REG_AL:  /* fall through */
				case X86_REG_AH:  /* fall through */
				case X86_REG_AX:  /* fall through */
				case X86_REG_EAX: /* fall through */
				case X86_REG_RAX:
					regs_free[0] = false;
					break;
				case X86_REG_BPL: /* fall through */
				case X86_REG_BP:  /* fall through */
				case X86_REG_EBP: /* fall through */
				case X86_REG_RBP:
					regs_free[1] = false;
					break;
				case X86_REG_BL:  /* fall through */
				case X86_REG_BH:  /* fall through */
				case X86_REG_BX:  /* fall through */
				case X86_REG_EBX: /* fall through */
				case X86_REG_RBX:
					regs_free[2] = false;
					break;
				case X86_REG_CL:  /* fall through */
				case X86_REG_CH:  /* fall through */
				case X86_REG_CX:  /* fall through */
				case X86_REG_ECX: /* fall through */
				case X86_REG_RCX:
					regs_free[3] = false;
					break;
				case X86_REG_DI:  /* fall through */
				case X86_REG_EDI: /* fall through */
				case X86_REG_RDI:
					regs_free[4] = false;
					break;
				case X86_REG_DL:  /* fall through */
				case X86_REG_DH:  /* fall through */
				case X86_REG_DX:  /* fall through */
				case X86_REG_EDX: /* fall through */
				case X86_REG_RDX:
					regs_free[5] = false;
					break;
				default:
					break;
				}
			}

			for (size_t wi=0; wi<write_count; ++wi) {

				u16 reg = regs_write[wi];

				switch (reg) {
				case X86_REG_IP:  /* fall through */
				case X86_REG_EIP: /* fall through */
				case X86_REG_RIP:
					panic("Is this really possible?");
					break;
				case X86_REG_SP:  /* fall through */
				case X86_REG_ESP: /* fall through */
				case X86_REG_RSP:
					rsp_access = CS_AC_WRITE;
					break;
				case X86_REG_AL:  /* fall through */
				case X86_REG_AH:  /* fall through */
				case X86_REG_AX:  /* fall through */
				case X86_REG_EAX:
				case X86_REG_RAX:
					regs_free[0] = false;
					break;
				case X86_REG_BPL: /* fall through */
				case X86_REG_BP:  /* fall through */
				case X86_REG_EBP: /* fall through */
				case X86_REG_RBP:
					regs_free[1] = false;
					break;
				case X86_REG_BL:  /* fall through */
				case X86_REG_BH:  /* fall through */
				case X86_REG_BX:  /* fall through */
				case X86_REG_EBX: /* fall through */
				case X86_REG_RBX:
					regs_free[2] = false;
					break;
				case X86_REG_CL:  /* fall through */
				case X86_REG_CH:  /* fall through */
				case X86_REG_CX:  /* fall through */
				case X86_REG_ECX: /* fall through */
				case X86_REG_RCX:
					regs_free[3] = false;
					break;
				case X86_REG_DI:  /* fall through */
				case X86_REG_EDI: /* fall through */
				case X86_REG_RDI:
					regs_free[4] = false;
					break;
				case X86_REG_DL:  /* fall through */
				case X86_REG_DH:  /* fall through */
				case X86_REG_DX:  /* fall through */
				case X86_REG_EDX: /* fall through */
				case X86_REG_RDX:
					regs_free[5] = false;
					break;
				default:
					break;
				}
			}

			switch (rip_access) {
			case CS_AC_INVALID:
				push_bytevector(ilist, insn->bytes, insn->size);
				break;
			case CS_AC_READ:
				switch (insn->id) {
				case X86_INS_PUSH: /* push DISP(%rip) */
					push_rip_push(ilist, insn);
					break;
				case X86_INS_JMP: /* jmp DISP(%rip) */
					push_rip_jmp(ilist, insn);
					break;
				case X86_INS_CALL: /* call DISP(%rip) */
					push_rip_call(ilist, insn);
					break;
				default:
					switch (rsp_access) {
					case CS_AC_INVALID:
					case CS_AC_WRITE:
						ensure_at_least_free(regs_free, 1);
						push_rip_generic(ilist, insn, regs_free);
						break;
					case CS_AC_READ:
						ensure_at_least_free(regs_free, 2);
						push_rip_read_rsp(ilist, insn, regs_free);
						break;
					}

					break;
				}
				break;
			default:
				break;
			}
		}
	}

	if (olx_descriptor) {

		u8 skip_redzone[] = {
			/* lea -128(%rsp), %rsp */
			0x48, 0x8d, 0x64, 0x24, 0x80,
		};
		push_bytevector(ilist, &skip_redzone, sizeof(skip_redzone));

		u8 push_rbx[] = {
			/* push %rbx */
			0x53,
		};
		push_bytevector(ilist, &push_rbx, sizeof(push_rbx));

		u8 load_descriptor[] = {
			/* lea DISP(%rip), %rbx */
			0x48, 0x8d, 0x1d, -1, -1, -1, -1,
		};
		struct resolve resolve;

		resolve.at    = ilist->size + 3;
		resolve.disp  = dlist->size;
		resolve.align = 4;

		push_bytevector(ilist, &load_descriptor, sizeof(load_descriptor));
		push_bytevector(dlist, olx_descriptor, sizeof(*olx_descriptor));
		push_bytevector(disps, &resolve, sizeof(resolve));

		push_abs_call(disps, ilist, dlist, continuation);
	} else {
		push_abs_jump(disps, ilist, dlist, continuation);
	}
}

static void phase2(bv_t *dispsbv, bv_t *ilist)
{
	size_t cnt;
	struct resolve *resolves;

	/* Double cast to avoid -Wcast-align */
	resolves = cast(struct resolve *, cast(void*, dispsbv->bytes));
	cnt      = dispsbv->size / sizeof(*resolves);

	for (size_t i=0; i<cnt; ++i) {

		struct resolve *resolve;
		u32 disp;

		resolve = &resolves[i];

		disp = (ilist->size - (resolve->at + resolve->align)) + resolve->disp;

		memcpy(ilist->bytes + resolve->at, &disp, sizeof(disp));
	}
}

static void merge(bv_t *ilist, bv_t *dlist, uptr *olx_addr, size_t *olx_size)
{
	u8 *buf;
	size_t old_size, size;
	size_t padding;

	old_size = size = ilist->size + dlist->size;

	buf = cast(u8*, make_olx_buffer(&size));

	padding = size - old_size;

	memcpy(buf, ilist->bytes, ilist->size);
	memcpy(buf + ilist->size, dlist->bytes, dlist->size);
	memset(buf + ilist->size + dlist->size, 0xcc, padding);

	*olx_addr = cast(uptr, buf);
	*olx_size = size;
}

void make_olx(cs_insn *insns, size_t insns_cnt,
	      uptr k,
	      u16 *offsets,
	      uptr *olx_addr,
	      size_t *olx_size,
	      const struct probe_descriptor *olx_descriptor)
{
	bv_t *displacements;
	bv_t *instruction_list;
	bv_t *data_list;

	displacements    = make_bytevector(16 * sizeof(size_t));
	instruction_list = make_bytevector(16);
	data_list        = make_bytevector(16);

	phase1(insns, insns_cnt, k,
	       offsets,
	       displacements,
	       instruction_list,
	       data_list,
	       olx_descriptor);

	phase2(displacements, instruction_list);

	merge(instruction_list, data_list, olx_addr, olx_size);

	drop_bytevector(displacements);
	drop_bytevector(instruction_list);
	drop_bytevector(data_list);
}
