	.text
	.global patch_me
	.global patch_me_fit
	.global patch_me_relative_call
	.global patch_me_relative_jump
	.global patch_me_relative_jump_cond
	.global patch_me_relative_mov
	.global patch_me_redundant_mov
	.global patch_me_relative_push
	.global patch_me_relative_cmp
	.global patch_me_punning
	.global patch_me_loopne
	.global patch_me_loope
	.global patch_me_loop
	.global patch_me_jrcxz
	.global patch_me_impossible
	.global patch_me_out_of_bound
	.type patch_me, %function
	.type fake_printf, %function
fake_printf:
	ret
	.align 64
patch_me:
	endbr64
	mov $0x0, %rdi
	push   %rbp
	mov    %rsp, %rbp
	.skip 0x2f, 0x90
patch_me_fit:
	mov    $0x402019, %rdi	/* fit */
	cmp    $0x402019, %rdi
	je     okay
	int3
okay:
	mov    $0x0, %rax
patch_me_relative_call:
	call   fake_printf	/* fit */
patch_me_relative_jump:
	jmp    next		/* fit */
	int3
continue:
	test   %rax, %rax
patch_me_relative_jump_cond:
	jne    error		/* fit */
	jmp    next2
continue2:
	movq   $0xafafafaf, %rax
patch_me_relative_mov:
	movq   0x6(%rip), %rax /* fit */
	test   %rax, %rax
	jz     continue3
	int3
	.skip 8, 0x00
continue3:
	mov $0xafafaf, %rcx
patch_me_redundant_mov:
	.skip 12, 0x66
	mov %rcx, %rax
	cmp %rcx, %rax
	jz continue4
	int3
continue4:
	movq $0xafafafaf, %rax
patch_me_relative_push:
	push 0x7(%rip)
	pop %rax
	test %rax, %rax
	jz continue5
	int3
	.skip 8, 0x00
continue5:
	movq $0x00000000, %rax
patch_me_relative_cmp:
	cmp 0x3(%rip), %rax
	je continue6
	int3
	.skip 8, 0x00
continue6:
patch_me_punning:
	xor %rax, %rax
	jmp continue7
	int3
continue7:
	mov $0x10, %rax
	mov $0x10, %rcx
loopne_again:
	test %rax, %rax
patch_me_loopne:
	lea -0x1(%rax), %rax
	loopne loopne_again
	test %rax, %rax
	jz continue8
	int3
continue8:
	xor %rsi, %rsi
	mov $0x10, %rax
	mov $0x10, %rcx
loope_again:
	lea -0x1(%rax), %rax
patch_me_loope:
	test %rsi, %rsi
	loope loope_again
	test %rax, %rax
	jz continue9
	int3
continue9:
	mov $0x10, %rax
	mov $0x10, %rcx
loop_again:
patch_me_loop:
	lea -0x1(%rax), %rax
	loop loop_again
	test %rax, %rax
	jz continue10
	int3
continue10:
	mov $0x10, %rax
	mov $0x10, %rcx
jrcxz_again:
	lea -0x1(%rcx), %rcx
patch_me_jrcxz:
	lea -0x1(%rax), %rax
	jrcxz jrcxz_skip
	jmp jrcxz_again
jrcxz_skip:
	test %rax, %rax
	jz continue11
	int3
continue11:
	mov %rbp, %rsp
	pop %rbp
patch_me_impossible:
	ret
patch_me_out_of_bound:
	.size patch_me, .-patch_me

	.global patch_me_helpers
	.type patch_me_helpers, %function
patch_me_helpers:
	.skip 255
next:
	jmp continue
	int3
next2:
	jmp continue2
	int3
error:
	int3
	.size patch_me_helpers, .-patch_me_helpers

	.global patch_me_leaf
	.global patch_me_leaf_jump
	.type patch_me_leaf, %function
patch_me_leaf:
	.cfi_startproc
	endbr64
	mov $0, %rax
	mov $0, %rsi
	mov $0x10, %rcx
fill_red_zone:
	mov %rax, -0x8(%rsp,%rsi,8)
	inc %rax
	dec %rsi
	loop fill_red_zone
patch_me_leaf_jump:
	mov $0, %rax
	mov %rsp, %rsi
	sub $0x8, %rsi
	mov $0x10, %rcx
loop_check:
	cmp %rax, (%rsi)
	jne fault
	inc %rax
	sub $8, %rsi
	loop loop_check
	ret
	.cfi_endproc
	.size patch_me_leaf, .-patch_me_leaf
fault:	int3
	.section .note.GNU-stack,"",@progbits
