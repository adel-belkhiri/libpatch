	/*
	 * SPDX-License-Identifier: LGPL-2.1-only
	 *
	 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
	 */

	.macro prologue
	push -0x8(%rsp)
	pop -0x88(%rsp)
	pushf
	sub $0x118, %rsp
	xchg %rax, 0x98(%rsp)
	xchg %rax, 0x118(%rsp)
	xchg %rax, 0x98(%rsp)

	/* status 0(%rsp) */

	/* gregs */
	movq %rax,   24(%rsp)
	movq %rbx,   32(%rsp)
	movq %rcx,   40(%rsp)
	movq %rdx,   48(%rsp)
	movq %rsi,   56(%rsp)
	movq %rdi,   64(%rsp)
	movq %rbp,   72(%rsp)
	movq %r8,    80(%rsp)
	movq %r9,    88(%rsp)
	movq %r10,   96(%rsp)
	movq %r11,   104(%rsp)
	movq %r12,   112(%rsp)
	movq %r13,   120(%rsp)
	movq %r14,   128(%rsp)
	movq %r15,   136(%rsp)

	/* pc:
	 *
	 * 128 (red-zone) + 152 (gregs) + 8 (pushfq).
	 *
	 * Minus 5 which is the size of the call.
	 */
	movq 0x120(%rsp), %rdi
	subq $5, %rdi
	movq %rdi, 8(%rsp)

	/* sp:
	 *
	 * 128 (red-zone) + 152 (gregs) + 8 (pushfq) + 8 (caller).
	 */
	movq %rsp, %rdi
	addq $0x128, %rdi
	movq %rdi, 16(%rsp)


	/* user_data 144(%rsp) */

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
	.endm

	.macro epilogue
	/* gregs */
	movq 24(%rsp),	%rax
	movq 32(%rsp),	%rbx
	movq 40(%rsp),	%rcx
	movq 48(%rsp),	%rdx
	movq 56(%rsp),	%rsi
	movq 64(%rsp),	%rdi
	movq 72(%rsp),	%rbp
	movq 80(%rsp),	%r8
	movq 88(%rsp),	%r9
	movq 96(%rsp),	%r10
	movq 104(%rsp), %r11
	movq 112(%rsp), %r12
	movq 120(%rsp), %r13
	movq 128(%rsp), %r14
	movq 136(%rsp), %r15

	/* Restore red-zone and flags */
	xchg %rax, 0x98(%rsp)
	xchg %rax, 0x118(%rsp)
	add $0x118, %rsp
	popf
	movq %rax, -0x8(%rsp)
	movq -0x88(%rsp), %rax

	.endm

	.text

	.global generic_handler
	.type generic_handler, %function
generic_handler:
	/*
	 * On x86-64, the red-zone (128 bytes above %rsp) can be used by by leaf
	 * functions without changing the content of the stack pointer.	This is a
	 * problem because we need to move %rsp before pushing anything on the stack.
	 * However, substracting an immediate value to %rsp modifies the flags register.
	 * Furthermore, the only way to save the flags register is to push it on the
	 * stack.  Thus, it's a chicken-and-egg problem.
	 *
	 * To mitigate that problem, there's two possible solutions.  The first solution
	 * is to do sixteen `push -0x8(%rsp)`.	This effectively substract 128 to %rsp
	 * while preserving the content of the red-zone.	 The second solution is the one
	 * used here and do clever `xchg` to achieve the same in a faster way.
	 *
	 * However, the current implementation of intermediate trampolines is corrupting
	 * the first 8 bytes of the red-zone.
	 *
	 * Using a testing program and perf(1), the second method as around 23 points
	 * less of overhead on a single thread program and peak at 33 points less of
	 * overhead for a 32 threads program on a 32 cores machine.
	 *
	 * To help understand the constants used, here's something to help:
	 *
	 *  128 bytes (redzone) => 0x80
	 *  152 bytes (context structure) => 0x98
	 *  280 bytes (sum of above) => 0x118
	 */
	prologue
	call dynamic_tp_entry

	/* Restore original stack pointer. */
	pop %rsp

	/* Store continuation (OLX). */
	test %rax, %rax
	jz got_unpatched
	movq %rax, 0x120(%rsp)
got_unpatched:
	epilogue
	retq

	.global generic_post_handler
	.type generic_post_handler, %function
generic_post_handler:
	/*
	 * Emulate call here.
	 *
	 * FIXME: Not okay for leaf functions
	 */
	push %rax
	prologue
	call dynamic_post_tp_entry

	pop %rsp

	/* Store continuation. */
	movq %rax, 0x120(%rsp)
	epilogue
	retq
