	/*
	 * SPDX-License-Identifier: LGPL-2.1-only
	 *
	 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
	 */
	.text
	.global fentry_handler
	.type fentry_handler, %function
	.global fentry_post_handler
	.type fentry_post_handler, %function
fentry_handler:
	.cfi_startproc
	/*
	 * [ctx...]:   <- SP
	 * 0x90(%rsp): flags
	 * 0x98(%rsp): PC (trampoline)
	 * 0xa0(%rsp): %rdi
	 */
	pushf
	.cfi_adjust_cfa_offset 0x8
	sub $0x90, %rsp
	.cfi_adjust_cfa_offset 0x90

	/* gregs */
	movq %rax,   16(%rsp)
	movq %rbx,   24(%rsp)
	movq %rcx,   32(%rsp)
	movq %rdx,   40(%rsp)
	movq %rsi,   48(%rsp)

	/* Real %rdi is on the stack. */
	movq 0xa0(%rsp), %rsi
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

	/* Stack pointer. */
	lea 0xa8(%rsp), %rsi
	movq %rsi, 8(%rsp)

	/* Pass context as second parameter. */
	movq %rsp, %rsi

	/* Use preserved register as base. */
	movq %rsp, %rbp
	.cfi_def_cfa_register %rbp

	/*
	 * Save original stack pointer.
	 *
	 * NOTE!  This double push %rbp is not a bug!  It's required to keep
	 * alignment with 16-byte as demanded by System V ABI.
	*/
	andq $0xfffffffffffffff0, %rsp
	push %rbp
	push %rbp

	call dynamic_tp_fentry

	/* Restore original stack pointer. */
	pop %rsp
	.cfi_def_cfa_register %rsp

	/* Store continuation (OLX). */
	movq %rax, 0x98(%rsp)

	/* Restore gregs. */
	movq 16(%rsp),	%rax
	movq 24(%rsp),	%rbx
	movq 32(%rsp),	%rcx
	movq 40(%rsp),	%rdx
	movq 48(%rsp),	%rsi
	/* movq 56(%rsp), %rdi ; Restored by OLX buffer. */
	movq 64(%rsp), %rbp
	movq 72(%rsp),	%r8
	movq 80(%rsp),	%r9
	movq 88(%rsp),	%r10
	movq 96(%rsp),	%r11
	movq 104(%rsp), %r12
	movq 112(%rsp), %r13
	movq 120(%rsp), %r14
	movq 128(%rsp), %r15

	/* Restore stack and flags. */
	add $0x90, %rsp
	.cfi_adjust_cfa_offset -0x90
	popf
	.cfi_adjust_cfa_offset -0x8

	retq
	.cfi_endproc

fentry_post_handler:
	/*
	 * We're coming from a return instruction.  We need to simulate a call
	 * from the parent to change the return value.
	 */
	push %rax

	/*
	 * [ctx...]:   <- SP
	 * 0x90(%rsp): flags
	 * 0x98(%rsp): %rax
	 */
	pushf
	sub $0x90, %rsp

	/* gregs */
	movq %rax,   16(%rsp)
	movq %rbx,   24(%rsp)
	movq %rcx,   32(%rsp)
	movq %rdx,   40(%rsp)
	movq %rsi,   48(%rsp)
	movq %rdi,   56(%rsp)
	movq %rbp,   64(%rsp)
	movq %r8,    72(%rsp)
	movq %r9,    80(%rsp)
	movq %r10,   88(%rsp)
	movq %r11,   96(%rsp)
	movq %r12,   104(%rsp)
	movq %r13,   112(%rsp)
	movq %r14,   120(%rsp)
	movq %r15,   128(%rsp)

	/* Stack pointer. */
	lea 0xa0(%rsp), %rsi
	movq %rsi, 8(%rsp)

	/* Pass context as first parameter. */
	movq %rsp, %rdi

	/*
	 * Save original stack pointer.
	 *
	 * NOTE!  This double push %rdi is not a bug!  It's required to keep
	 * alignment with 16-byte as demanded by System V ABI.
	 */
	andq $0xfffffffffffffff0, %rsp
	push %rdi
	push %rdi

	call dynamic_tp_fentry_exit

	/* Restore original stack pointer. */
	pop %rsp

	/* Store continuation (OLX). */
	movq %rax, 0x98(%rsp)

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
	add $0x90, %rsp
	popf

	retq
