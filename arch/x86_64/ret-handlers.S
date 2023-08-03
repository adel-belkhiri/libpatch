	# SPDX-License-Identifier: LGPL-2.1-only
	#
	# Copyright (c) 2023 Olivier Dion <odion@efficios.com>
	.text
	.global ret_handler
	.type ret_handler, %function
	.global ret_post_handler
	.type ret_post_handler, %function

	# ret_post_handler is coming from a return of the function.  To reeuse
	# the code for ret_handler, a call most be simulated.
ret_post_handler:
	endbr64
	# Save red-zone.  This is not stricly necessary since System V ABI
	# stipulated that red-zone is not shared between function.
	lea -128(%rsp), %rsp

	# Since the thread is not coming from a trampoline, the trampoline
	# descriptor must be NULL.
	push %rbx
	xor %rbx, %rbx

	# Simulate a call.
	push %rbx

ret_handler:
	.cfi_startproc

	endbr64
	# Here what the stack frame looks like.
	#
	# 0x98(%rsp): flags
	# 0xa0(%rsp): PC (trampoline)
	# 0xa8(%rsp): %rbx
	# 0xb0(%rsp): [preseved red-zone] (128 bytes)

	# Register allocations:
	#
	# %rdi = pointer to struct patch_exec_context
	# %rsi = pointer to trampoline descriptor

	# Saving flags register before subtracting stack pointer.  We could
	# also do a load effective address on %rsp instead and save the flags
	# register later or even conditionally.
	pushf
	.cfi_adjust_cfa_offset 0x8
	sub $0x98, %rsp
	.cfi_adjust_cfa_offset 0x98

	# Saving general purpose registers.
	mov %rax, 16(%rsp)

	# Real %rbx is on the stack.
	mov 0xa8(%rsp), %rax
	mov %rax, 24(%rsp)

	mov %rcx,   32(%rsp)
	mov %rdx,   40(%rsp)
	mov %rsi,   48(%rsp)
	mov %rdi,   56(%rsp)
	mov %rbp,   64(%rsp)
	mov %r8,    72(%rsp)
	mov %r9,    80(%rsp)
	mov %r10,   88(%rsp)
	mov %r11,   96(%rsp)
	mov %r12,   104(%rsp)
	mov %r13,   112(%rsp)
	mov %r14,   120(%rsp)
	mov %r15,   128(%rsp)

	# Stack pointer. (0xb0 + 128 [redzone])
	lea 0x130(%rsp), %rsi
	movq %rsi, 8(%rsp)

	# Pointer to struct patch_exec_context.
	movq %rsp, %rdi

	# Pointer to extended states in execution context.
	lea 144(%rsp), %rsi

	# Use preserved register as base.
	movq %rsp, %rbp
	.cfi_def_cfa_register %rbp

	# Save xmm0-xmm7 for floating parameters as System V ABI.  This is
	# necessary because even with register analysis, we do not know the
	# types of the arguments to the function, which might be passed down to
	# another function.
	sub $0x80, %rsp
	movdqu %xmm0, 0x00(%rsp)
	movdqu %xmm1, 0x10(%rsp)
	movdqu %xmm2, 0x20(%rsp)
	movdqu %xmm3, 0x30(%rsp)
	movdqu %xmm4, 0x40(%rsp)
	movdqu %xmm5, 0x50(%rsp)
	movdqu %xmm6, 0x60(%rsp)
	movdqu %xmm7, 0x70(%rsp)

	# Set trampoline descriptor as second parameter.
	mov %rbx, %rsi

	# Align stack for call to C
	andq $0xfffffffffffffff0, %rsp

	# Enter C routine
	call ret_handler_generic

	# Restore xmm registers.
	movdqu 0x00(%rsp), %xmm0
	movdqu 0x10(%rsp), %xmm1
	movdqu 0x20(%rsp), %xmm2
	movdqu 0x30(%rsp), %xmm3
	movdqu 0x40(%rsp), %xmm4
	movdqu 0x50(%rsp), %xmm5
	movdqu 0x60(%rsp), %xmm6
	movdqu 0x70(%rsp), %xmm7

	# Restore stack.
	mov %rbp, %rsp
.cfi_def_cfa_register %rsp

	# Restore continuation.
	mov %rax, 0xa0(%rsp)

	# Restore gregs.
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

	# Restore stack and flags.
	add $0x98, %rsp
	.cfi_adjust_cfa_offset -0x98
	popf
	.cfi_adjust_cfa_offset -0x8

	# Unwind to preserved red-zone.
	retq $0x88
	.cfi_endproc
	.section .note.GNU-stack,"",@progbits
