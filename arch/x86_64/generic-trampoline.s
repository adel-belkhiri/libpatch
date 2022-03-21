        .text
        .global libpatch_generic_trampoline
        .type libpatch_generic_trampoline, %function
libpatch_generic_trampoline:

        /* save status */
        pushfq

        .cfi_startproc
        sub $152, %rsp
        .cfi_adjust_cfa_offset 152

        /* user data 0(%rsp) */

        /* gregs */
        movq %rax,   32(%rsp)
	movq %rbx,   40(%rsp)
	movq %rcx,   48(%rsp)
	movq %rdx,   56(%rsp)
        movq %rsi,   64(%rsp)
        movq %rdi,   72(%rsp)
        movq %rbp,   80(%rsp)
        movq %r8,    88(%rsp)
        movq %r9,    96(%rsp)
        movq %r10,   104(%rsp)
        movq %r11,   112(%rsp)
        movq %r12,   120(%rsp)
        movq %r13,   128(%rsp)
	movq %r14,   136(%rsp)
	movq %r15,   144(%rsp)

        /* status */
        movq 152(%rsp), %rdi
        movq %rdi, 24(%rsp)

        /* sp:
	 *
	 * 152 (gregs) + 8 (pushfq) + 8 (caller).
	 */
        movq %rsp, %rdi
        addq $168, %rdi
        movq %rdi, 16(%rsp)

        /* pc:
	 *
	 * 152 (gregs) + 8 (pushfq).
	 *
	 * Minus 5 which is the size of the call.
	 */
        movq 160(%rsp), %rdi
        subq $5, %rdi
        movq %rdi, 8(%rsp)

	/* Pass context as first parameter. */
	movq %rsp, %rdi

	/* Align stack pointer to 16-byte according to System V ABI. */
	andq $0xfffffffffffffff0, %rsp

        /* Save original stack pointer. */
	push %rdi

	call dynamic_tp_entry

        /* Restore original stack pointer. */
	pop %rsp

        /* Store continuation (OLX). */
        movq %rax, 160(%rsp)

	/* gregs */
        movq 32(%rsp),  %rax
	movq 48(%rsp),  %rcx
	movq 56(%rsp),  %rdx
        movq 64(%rsp),  %rsi
        movq 72(%rsp),  %rdi
        movq 88(%rsp),  %r8
        movq 96(%rsp),  %r9
        movq 104(%rsp), %r10
        movq 112(%rsp), %r11

	add $152, %rsp
        .cfi_adjust_cfa_offset -152

        /* restore status */
        popfq

        retq
        .cfi_endproc
