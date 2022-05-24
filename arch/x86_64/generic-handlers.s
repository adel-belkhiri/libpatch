	/*
	 * SPDX-License-Identifier: LGPL-2.1-only
	 *
	 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
	 */
	.text
	.global generic_handler
	.type generic_handler, %function
generic_handler:
        /*
         * %rdi was pushed on the stack by the trampoline.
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
        movq 0xa0(%rsp), %rsi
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

	call dynamic_tp_entry

	/* Restore original stack pointer. */
	pop %rsp

	/* Store continuation (OLX). */
	test %rax, %rax
	jz got_unpatched
        /* 152 (ctx) + 8 (%rdi) */
	movq %rax, 0xa0(%rsp)
got_unpatched:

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
	movq 96(%rsp), %r11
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

	.global generic_post_handler
	.type generic_post_handler, %function
generic_post_handler:
        /*
         * We're coming from the OLX buffer.  We need to simulate a call to change the return value.
         */
        push %rax
        pushf
        sub $0x90, %rsp

	/* status 0(%rsp) */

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
	 *
	 * There's no valid program counter on the stack for us to use.
         * We can however use the one stored in the TLS structure.
	 */
	/* movq 0xa0(%rsp), %rdi
	   subq $5, %rsi
	   movq %rdi, 0(%rsp) */

	/* sp:
	 *
	 * 152 (ctx) + 8 (dummy caller).
	 */
	movq %rsp, %rdi
	addq $0xa0, %rdi
	movq %rdi, 8(%rsp)

        /* user_data 136(%rsp) */

        /* Pass context as first parameter. */
	movq %rsp, %rdi

        andq $0xfffffffffffffff0, %rsp
	push %rdi
	push %rdi

        call dynamic_post_tp_entry

        pop %rsp

        /* 152 (ctx) */
        movq %rax, 0x98(%rsp)

        /* Restore gregs. */
        movq 16(%rsp),	%rax
	movq 24(%rsp),	%rbx
	movq 32(%rsp),	%rcx
	movq 40(%rsp),	%rdx
	movq 48(%rsp),	%rsi
	movq 56(%rsp),  %rdi
	movq 64(%rsp),	%rbp
	movq 72(%rsp),	%r8
	movq 80(%rsp),	%r9
	movq 88(%rsp),	%r10
	movq 96(%rsp), %r11
	movq 104(%rsp), %r12
	movq 112(%rsp), %r13
	movq 120(%rsp), %r14
	movq 128(%rsp), %r15

        add $0x90, %rsp
        popf

	retq
