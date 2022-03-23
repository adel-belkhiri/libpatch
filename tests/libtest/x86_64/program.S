	.text
	.global patch_me
        .global patch_me_fit
        .global patch_me_relative_call
        .global patch_me_relative_jump
        .global patch_me_relative_jump_cond
        .global patch_me_relative_mov
        .global patch_me_relative_push
        .global patch_me_relative_cmp
        .global patch_me_too_small
        .global patch_me_out_of_bound
	.type patch_me, %function
fake_printf:
	ret
patch_me:
	push   %rbp
	mov    %rsp,%rbp
	sub    $0x10,%rsp
	mov    %edi,-0x4(%rbp)
	mov    -0x4(%rbp),%eax
	mov    %eax,%esi
patch_me_fit:
	mov    $0x402019,%edi   /* fit */
	mov    $0x0,%eax
patch_me_relative_call:
	call   fake_printf      /* fit */
patch_me_relative_jump:
	jmp    next             /* fit */
	int3
continue:
	test   %rax, %rax
patch_me_relative_jump_cond:
	jne    error            /* fit */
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
        movq $0xafafafaf, %rax
patch_me_relative_push:
        push 0x7(%rip)
        pop %rax
        test %rax, %rax
        jz continue4
        int3
        .skip 8, 0x00
continue4:
        movq $0x00000000, %rax
patch_me_relative_cmp:
        cmp 0x3(%rip), %rax
        je continue5
        int3
        .skip 8, 0x00
continue5:
	leave
patch_me_too_small:
	ret
patch_me_out_of_bound:
	.size patch_me, .-patch_me
	.skip 255
next:
	jmp continue
	int3
next2:
	jmp continue2
	int3
error:
        int3
