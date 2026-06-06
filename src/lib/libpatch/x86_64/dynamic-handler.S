	# SPDX-License-Identifier: LGPL-2.1-only
	#
	# Copyright (c) 2025 Olivier Dion <odion@efficios.com>
        #
        # The dynamic generic handler is used for handling probe invocation
        # when the real program counter is unknown statically.  This is
        # currently used by the post probe of the AROUND execution model for
        # indirect branch instructions.
	.text
	.global dynamic_handler
	.type dynamic_handler, %function
dynamic_handler:
        # Upon entering the handler, this is the stack layout:
        #
        # 0x00: Caller PC (OLX)
        # 0x08: Displacement to probe descriptor
        # 0x10: Real PC of indirect branch
        # 0x18: [preserved red-zone] (128 bytes)
        # 0x98: Real stack pointer
	.cfi_startproc

        # The endbr64 instruction is required for supporting Intel CET, since
        # the handler is called from the OLx using an indirect call.
	endbr64

        # The %rbx register is saved onto the stack and is used as
        # a scratch register before allocating the probe context structure.
	push %rbx
	.cfi_adjust_cfa_offset 0x8

	# Saving flags register before subtracting stack pointer.  We could
	# also do a load effective address on %rsp instead and save the flags
	# register later or even conditionally.
	pushf
	.cfi_adjust_cfa_offset 0x8

	# Load caller address and add to it
        # the probe displacement to get the address of the
        # probe descriptor structure.
        #
        # Stack layout:
        # 0x00: eflags
        # 0x08: Real %rbx
        # 0x10: Caller PC (OLX)
        # 0x18: Displacement to probe descriptor
	mov 0x10(%rsp), %rbx
	add 0x18(%rsp), %rbx

        # Allocate space for the probe context.
        #
        # Stack layout:
        # 0x00: probe context
        # 0x98: eflags
        # 0xa0: Real %rbx
        # 0xa8: Caller PC (OLX)
        # 0xb0: Displacement to probe descriptor
        # 0xb8: Real PC of indirect branch
        # ...
	sub $0x98, %rsp
	.cfi_adjust_cfa_offset 0x98

	# Saving general purpose registers.  This is ABI with the user.
        # See libpatch/x86_64/patch.h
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

	# Real stack pointer:
	#  probe context: 0x98
	#  eflags: 0x8
	#  Real %rbx: 0x8
	#  Caller PC: 0x8
	#  Displacement to probe descriptor: 0x8
        #  Real PC of indirect branch: 0x8
	#  Preserved red-zone: 0x80
        # Total: 0x140
	lea 0x140(%rsp), %rsi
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
	# Parameters to dynamic_handler_C:
        # 1: Probe context
        # 2: Probe descriptor
        # 3: Real PC of indirect branch
	mov %r12, %rdi
        mov %rbx, %rsi
        mov 0xb8(%rbp), %rdx

	# Call the probe.
	call dynamic_handler_C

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

	# Return to caller while unwinding things at the same time:
        #  Displacement to probe descriptor: 0x8
        #  Real PC of indirect branch: 0x8
        #  Preserved red-zone: 0x80
        # Total: 0x90
	retq $0x90

	# End of the handler here.  The next instructions are slow paths.
        #################################################################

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

        # Variant entry used for AROUND probes on indirect near calls, where
        # the OLX branches through the resolved target instead of replaying
        # the original instruction, whose register or memory operand the post
        # probe may have invalidated.  Park the resolved target at the top of
        # the application red-zone (real %rsp - 8) and continue with the
        # common handler; the OLX consumes the slot right after the handler
        # returns, with a `call *-0x8(%rsp)' instruction.
        #
        # Writing the red-zone is only legal because this entry is reserved
        # for calls: at a call site the red-zone is dead, since the callee
        # frame overlaps it.  The slot also survives signals, as the kernel
        # skips the red-zone when pushing signal frames.
	.global dynamic_handler_indirect_call
	.type dynamic_handler_indirect_call, %function
dynamic_handler_indirect_call:
	.cfi_startproc
	endbr64

        # Same stack layout as dynamic_handler:
        #
        # 0x00: Caller PC (OLX)
        # 0x08: Displacement to probe descriptor
        # 0x10: Real PC of indirect branch
        # 0x18: [preserved red-zone] (128 bytes)
        # 0x98: Real stack pointer
	push %rbx
	.cfi_adjust_cfa_offset 0x8
	mov 0x18(%rsp), %rbx
	mov %rbx, 0x98(%rsp)
	pop %rbx
	.cfi_adjust_cfa_offset -0x8
	jmp dynamic_handler
	.cfi_endproc
	.section .note.GNU-stack,"",@progbits
