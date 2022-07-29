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
	/*
	 * [ctx...]:  <- SP
	 * 0x90(%rsp): flags <- SP
	 * 0x98(%rsp): %rdi
	 * 0xa0(%rsp): PC
	 */
	pushf
	sub $0x90, %rsp

	/* gregs */
	movq %rax,   16(%rsp)
	movq %rbx,   24(%rsp)
	movq %rcx,   32(%rsp)
	movq %rdx,   40(%rsp)
	movq %rsi,   48(%rsp)

	/* Real %rdi is on the stack already. */
	movq 0x98(%rsp), %rsi
	movq %rsi,   56(%rsp)

	movq %rbp,   64(%rsp)
	movq %r8,    72(%rsp)
	movq %r9,    80(%rsp)
	movq %r10,   88(%rsp)
	movq %r11,   96(%rsp)
	movq %r12,   104(%rsp)
	movq %r13,   112(%rsp)
	movq %r14,   120(%rsp)
	movq %r15,   128(%rsp)

	/* pc:
	 *
	 * 152 (ctx) + 8 (%rdi).
	 *
	 * Minus 5 which is the size of the call.
	 */
	movq 0xa0(%rsp), %rsi
	subq $5, %rsi
	movq %rsi, 0(%rsp)

	/* sp:
	 *
	 * 152 (ctx) + 8 (%rdi) + 8 (caller).
	 */
	movq %rsp, %rsi
	addq $0xa8, %rsi
	movq %rsi, 8(%rsp)

	/* user_data 136(%rsp) */

	/* Pass context as second parameter. */
	movq %rsp, %rsi

	/*
	 * Save original stack pointer.
	 *
	 * NOTE!  This double push %rdi is not a bug!  It's required to keep
	 * alignment with 16-byte as demanded by System V ABI.
	 */
	andq $0xfffffffffffffff0, %rsp
	push %rsi
	push %rsi

	call dynamic_tp_fentry

	/* Restore original stack pointer. */
	pop %rsp

	/*
	 * Store continuation (OLX).
	 *
	 * 152 (ctx) + 8 (%rdi)
	 */
	movq %rax, 0xa0(%rsp)

	/* Restore gregs. */
	movq 16(%rsp),	%rax
	movq 24(%rsp),	%rbx
	movq 32(%rsp),	%rcx
	movq 40(%rsp),	%rdx
	movq 48(%rsp),	%rsi
	/* movq 56(%rsp), %rdi Already on the stack. */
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

	/* Restore original %rdi. */
	pop %rdi

	retq

fentry_post_handler:
	/*
	 * We're coming from a return instruction.  We need to simulate a call
	 * from the parent to change the return value.
	 */
	push %rax

	/*
	 * [ctx...]:  <- SP
	 * 0x90(%rsp): flags <- SP
	 * 0x98(%rsp): %rdi
	 * 0xa0(%rsp): PC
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

	/* pc:
	 * FIXME
	 */
	movq $0x0, 0x0(%rsp)

	/* sp:
	 *
	 * 152 (ctx) + 8 (%rax)
	 */
	movq %rsp, %rsi
	addq $0xa0, %rsi
	movq %rsi, 8(%rsp)

	/* user_data 136(%rsp) */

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

	/*
	 * Store continuation (OLX).
	 *
	 * 152 (ctx)
	 */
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
