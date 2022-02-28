        .data
        .global libpatch_trampoline_fit
        .global libpatch_trampoline_fit_end
        .global libpatch_trampoline_fit_call_offset
        .global libpatch_trampoline_fit_olx_offset:
        .global libpatch_trampoline_fit_ret_offset:
libpatch_trampoline_fit:

        prologue

        /* Call tracepoint */
        call *(%rip)
libpatch_trampoline_fit_call_offset:
        hole 8

        epilogue

        /* OLX */
libpatch_trampoline_fit_olx_offset:
        hole 15

	jmp *(%rip)
libpatch_trampoline_fit_ret_offset:
        hole 8
libpatch_trampoline_fit_end:
