	# SPDX-License-Identifier: LGPL-2.1-only
	#
	# Copyright (c) 2023 Olivier Dion <odion@efficios.com>
	.text
	.global generic_handler
	.type generic_handler, %function
	# Here what the stack frame looks like.
	#
	# 0x98(%rsp): flags
	# 0xa0(%rsp): %rbx (real one)
	# 0xa8(%rsp): PC (trampoline)
	# 0xb0(%rsp): Displacement to probe descriptor
	# 0xb8(%rsp): [preseved red-zone] (128 bytes)
generic_handler:
	.cfi_startproc
	endbr64

	push %rbx
	.cfi_adjust_cfa_offset 0x8

	# Saving flags register before subtracting stack pointer.  We could
	# also do a load effective address on %rsp instead and save the flags
	# register later or even conditionally.
	pushf
	.cfi_adjust_cfa_offset 0x8

	# Load caller address.
	mov 0x10(%rsp), %rbx
	# Add the probe displacement
	add 0x18(%rsp), %rbx

	# Register allocations:
	#
	# %rbx	= trampoline-descriptor & continuation
	# %rbp	= saved (before extended states allocation) %rsp
	# %r12	= pointer to struct patch_exec_context
	# %r13	= &errno
	# %r14d = saved errno
	# %r15b = states
	sub $0x98, %rsp
	.cfi_adjust_cfa_offset 0x98

	# Saving general purpose registers.
	mov %rax, 16(%rsp)

	# Real %rbx is on the stack.
	mov 0xa0(%rsp), %rax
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

	# Stack pointer.
	# Allocation: 0x98
	# Push flag: 0x8
	# Push %rbx: 0x8
	# Caller address: 0x8
	# Caller push DISP32: 0x8
	# Caller red-zone preserve: 0x80
	lea 0x138(%rsp), %rsi
	movq %rsi, 8(%rsp)

	# Pointer to struct patch_exec_context.
	movq %rsp, %r12

	# Pointer to extended states in execution context.
	lea 144(%rsp), %rsi

	# Use preserved register as base.
	movq %rsp, %rbp
	.cfi_def_cfa_register %rbp

	# Allocate extended states.
	sub xsave_max_size(%rip), %rsp
	andq $0xffffffffffffffc0, %rsp
	mov %rsp, (%rsi)

	# Save xmm0-xmm7 for floating parameters as System V ABI.  This is
	# necessary because even with register analysis, we do not know the
	# types of the arguments to the function, which might be passed down to
	# another function.
	#
	# However, when the probe declares no SSE registers (TRAMPOLINE_SKIP_XMM,
	# states bit 3), its callback is known to be SSE-free, so the
	# application's xmm0-7 are already preserved and this whole block can be
	# skipped.  Load states early (rbx still holds the descriptor; r15 is
	# callee-saved so it survives the probe call and is reused by the
	# restore-side gate below).
	sub $0x80, %rsp
	movb 0x20(%rbx), %r15b
	test $0x8, %r15b
	jnz 1f
	movdqu %xmm0, 0x00(%rsp)
	movdqu %xmm1, 0x10(%rsp)
	movdqu %xmm2, 0x20(%rsp)
	movdqu %xmm3, 0x30(%rsp)
	movdqu %xmm4, 0x40(%rsp)
	movdqu %xmm5, 0x50(%rsp)
	movdqu %xmm6, 0x60(%rsp)
	movdqu %xmm7, 0x70(%rsp)
1:

	# Get errno pointer and save its value.	 Assuming that this function
	# does not touch extended states other than XMM registers.
	call __errno_location
	mov %rax, %r13
	mov (%r13), %r14d

	# states already loaded into %r15b before the xmm-save gate above; %r15
	# is callee-saved and __errno_location preserves it, so no reload needed.

	# Maybe xsave.
	test $0x1, %r15b
	jnz do_xsave
after_xsave:
	# Set context as first parameter.
	mov %r12, %rdi

	# real_pc
	mov 0x08(%rbx), %rdx
	mov %rdx, 0x0(%rdi)

	# user_data
	mov 0x10(%rbx), %rdx
	mov %rdx, 0x88(%rdi)

	# Set post state as second parameter
	# NOTE: This is dependant on the value of PROBE_STATE_POST.
	mov %r15, %rsi
	and $0x4, %rsi

	# Call the probe.
	call *(%rbx)

	# Restore errno if changed.
	cmp (%r13), %r14d
	jne restore_errno
after_errno_restored:
	# Restore xmm registers (only if they were saved above; r15b still
	# holds the states byte, preserved across the probe call).
	test $0x8, %r15b
	jnz 2f
	movdqu 0x00(%rsp), %xmm0
	movdqu 0x10(%rsp), %xmm1
	movdqu 0x20(%rsp), %xmm2
	movdqu 0x30(%rsp), %xmm3
	movdqu 0x40(%rsp), %xmm4
	movdqu 0x50(%rsp), %xmm5
	movdqu 0x60(%rsp), %xmm6
	movdqu 0x70(%rsp), %xmm7
2:

	# Maybe xrstor
	test $0x2, %r15b
	jnz do_xrstor
after_xrstor:
	# Restore stack.
	mov %rbp, %rsp
.cfi_def_cfa_register %rsp

	# Restore gregs.
	movq 16(%rsp), %rax
	movq 24(%rsp), %rbx
	movq 32(%rsp), %rcx
	movq 40(%rsp), %rdx
	movq 48(%rsp), %rsi
	movq 56(%rsp), %rdi
	movq 64(%rsp), %rbp
	movq 72(%rsp), %r8
	movq 80(%rsp), %r9
	movq 88(%rsp), %r10
	movq 96(%rsp), %r11
	movq 104(%rsp), %r12
	movq 112(%rsp), %r13
	movq 120(%rsp), %r14
	movq 128(%rsp), %r15

	# Restore stack and flags.
	add $0x98, %rsp
	.cfi_adjust_cfa_offset -0x98
	popf
	.cfi_adjust_cfa_offset -0x8

	# Skip saved rbx.
	lea 0x8(%rsp), %rsp
	.cfi_adjust_cfa_offset -0x8

	# Unwind probe descriptor and red-zone.
	retq $0x88
	# End of the handler here.  The next instructions are slow paths.

do_xsave:
	# This is mind-blowing.	 The 64 bytes of the XSAVE header at offset 512
	# must be full of zero or the processor can fault. Check Intel manual
	# volume 1, XSAVE header, operation of XSAVE and operation of XRSTOR.
	#
	# This memset was generated by GCC.
	lea 0x280(%rsp), %rdi
	pxor	%xmm0, %xmm0
	movups	%xmm0, (%rdi)
	movups	%xmm0, 16(%rdi)
	movups	%xmm0, 32(%rdi)
	movups	%xmm0, 48(%rdi)
	movdqu (%rsp), %xmm0
	mov $0xffffffff, %eax
	mov $0xffffffff, %edx
	xsave 0x80(%rsp)
	jmp after_xsave
restore_errno:
	mov %r14d, (%r13)
	jmp after_errno_restored
do_xrstor:
	mov $0xffffffff, %eax
	mov $0xffffffff, %edx
	xrstor 0x80(%rsp)
	jmp after_xrstor
	.cfi_endproc
	.section .note.GNU-stack,"",@progbits
