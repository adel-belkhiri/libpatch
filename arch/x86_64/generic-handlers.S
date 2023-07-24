	/*
	 * SPDX-License-Identifier: LGPL-2.1-only
	 *
	 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
	 */
	.text
	.global generic_handler
	.type generic_handler, %function
	.global generic_post_handler
	.type generic_post_handler, %function

	/*
	 * We're coming from the OLX buffer.  We need to simulate a call to
	 * change the return value.
	 */
generic_post_handler:
	endbr64
	lea -128(%rsp), %rsp
	push %rdi
	push %rax
	xor %rdi, %rdi
generic_handler:
	.cfi_startproc
	endbr64
	/*
	 * [ctx...]:   <- SP
	 * 0x98(%rsp): flags
	 * 0xa0(%rsp): PC (trampoline)
	 * 0xa8(%rsp): %rdi
	 * 0xb0(%rsp): [preseved red-zone] (128 bytes)
	 */
	pushf
	.cfi_adjust_cfa_offset 0x8
	sub $0x98, %rsp
	.cfi_adjust_cfa_offset 0x98

	/* gregs */
	movq %rax,   16(%rsp)
	movq %rbx,   24(%rsp)
	movq %rcx,   32(%rsp)
	movq %rdx,   40(%rsp)
	movq %rsi,   48(%rsp)

	/* Real %rdi is on the stack. */
	movq 0xa8(%rsp), %rsi
	movq %rsi, 56(%rsp)

	movq %rbp,   64(%rsp)
	movq %r8,    72(%rsp)
	movq %r9,    80(%rsp)
	movq %r10,   88(%rsp)
	movq %r11,   96(%rsp)
	movq %r12,   104(%rsp)
	movq %r13,   112(%rsp)
	movq %r14,   120(%rsp)
	movq %r15,   128(%rsp)

	/* Stack pointer. (0xb0 + 128 [redzone]) */
	lea 0x130(%rsp), %rsi
	movq %rsi, 8(%rsp)

	/* Pass context as second parameter. */
	movq %rsp, %rsi

	/* Use preserved register as base. */
	movq %rsp, %rbp
	.cfi_def_cfa_register %rbp

	/* Extended states location in context. */
	lea 144(%rsp), %rbx

	/* Allocate extended states. */
	sub xsave_max_size(%rip), %rsp
	andq $0xffffffffffffffc0, %rsp
	mov %rsp, (%rbx)

	/* Save xmm0-xmm7 for floating parameters. */
	sub $0x80, %rsp
	movdqu %xmm0, 0x00(%rsp)
	movdqu %xmm1, 0x10(%rsp)
	movdqu %xmm2, 0x20(%rsp)
	movdqu %xmm3, 0x30(%rsp)
	movdqu %xmm4, 0x40(%rsp)
	movdqu %xmm5, 0x50(%rsp)
	movdqu %xmm6, 0x60(%rsp)
	movdqu %xmm7, 0x70(%rsp)

	/* Pointer to xmm location. */
	mov %rsp, %rbx

	/*
	 * Save original stack pointer.
	 *
	 * NOTE!  This double push %rbp is not a bug!  It's required to keep
	 * alignment with 16-byte as demanded by System V ABI.
	*/
	andq $0xfffffffffffffff0, %rsp
	push %rbp
	push %rbp

	call dynamic_tp_entry_x86

	/* Restore original stack pointer. */
	pop %rsp
	.cfi_def_cfa_register %rsp


	/* Restore xmm registers. */
	movdqu 0x00(%rbx), %xmm0
	movdqu 0x10(%rbx), %xmm1
	movdqu 0x20(%rbx), %xmm2
	movdqu 0x30(%rbx), %xmm3
	movdqu 0x40(%rbx), %xmm4
	movdqu 0x50(%rbx), %xmm5
	movdqu 0x60(%rbx), %xmm6
	movdqu 0x70(%rbx), %xmm7

	/* Restore continuation. */
	mov %rax, 0xa0(%rsp)

	/* Restore gregs. */
	movq 16(%rsp),	%rax
	movq 24(%rsp),	%rbx
	movq 32(%rsp),	%rcx
	movq 40(%rsp),	%rdx
	movq 48(%rsp),	%rsi
	movq 56(%rsp),	%rdi
	movq 64(%rsp),	%rbp
	movq 72(%rsp),	%r8
	movq 80(%rsp),	%r9
	movq 88(%rsp),	%r10
	movq 96(%rsp),	%r11
	movq 104(%rsp), %r12
	movq 112(%rsp), %r13
	movq 120(%rsp), %r14
	movq 128(%rsp), %r15

	/* Restore stack and flags. */
	add $0x98, %rsp
	.cfi_adjust_cfa_offset -0x98
	popf
	.cfi_adjust_cfa_offset -0x8

	/* rdi + red zone */
	retq $0x88
	.cfi_endproc
	.section .note.GNU-stack,"",@progbits
