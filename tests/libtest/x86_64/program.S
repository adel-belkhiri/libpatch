	.text
	.global patch_me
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
	mov    $0x402019,%edi   /* fit */
	mov    $0x0,%eax
	call   fake_printf      /* fit-relative-call */
	jmp    next             /* fit-relative-jump */
	int3
continue:
	test   %rax, %rax
	jne    error            /* fit-relative-jump-cond */
	jmp    next2
continue2:
        movq   $0xafafafaf, %rax
        movq   0x6(%rip), %rax /* fit-relative-mov */
        test   %rax, %rax
        jz     continue3
        int3
        .skip 8, 0x00
continue3:
        movq $0xafafafaf, %rax
        push 0x7(%rip)
        pop %rax
        test %rax, %rax
        jz continue4
        int3
        .skip 8, 0x00
continue4:
        movq $0x00000000, %rax
        cmp 0x3(%rip), %rax
        je continue5
        int3
        .skip 8, 0x00
continue5:
	leave
	ret                    /* too-small */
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
