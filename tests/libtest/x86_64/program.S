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
	mov    $0x402019,%edi
	mov    $0x0,%eax
	call   fake_printf
	nop
	leave
	ret
	.size patch_me, .-patch_me
