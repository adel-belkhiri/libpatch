	/*
	 * SPDX-License-Identifier: LGPL-2.1-only
	 *
	 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
	 */
	.text
	.global leaf_handler
	.type leaf_handler, %function
	.global leaf_post_handler
	.type leaf_post_handler, %function
leaf_post_handler:
	lea -128(%rsp), %rsp
	push %rdi
	xor %rdi, %rdi
leaf_handler:
	pushf

	/*
	 * 144 (ctx - flags)
	 */
	sub $0x90, %rsp

	/* status 0(%rsp) */

	/* gregs */
	movq %rax,   16(%rsp)
	movq %rbx,   24(%rsp)
	movq %rcx,   32(%rsp)
	movq %rdx,   40(%rsp)
	movq %rsi,   48(%rsp)

	/* Real %rdi is on the stack. */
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
	 * Since we're coming from a leaf function, the program counter
	 * is the trampoline tag.
	 *
	 * 0(%rsp)
	 */

	/* sp:
	 *
	 * 128 (red-zone) + 152 (ctx) + 8 (%rdi).
	 */
	movq %rsp, %rsi
	addq $0x120, %rsi
	movq %rsi, 8(%rsp)

	/* user_data 144(%rsp) */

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

	call dynamic_tp_leaf_entry

	pop %rsp

	/*
	 * Store continuation (OLX)
	 * into where %rdi is currently saved.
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

	add $0x90, %rsp
	popf

	ret
