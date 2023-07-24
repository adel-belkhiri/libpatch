#ifndef LIBPATCH_ARCH_INTERNAL_H
#define LIBPATCH_ARCH_INTERNAL_H

static inline void cpuid(u32 in_eax, u32 in_ecx,
			 u32 *out_eax, u32 *out_ebx,
			 u32 *out_ecx, u32 *out_edx)
{
	register u32 eax asm ("eax") = in_eax;
	register u32 ebx asm ("ebx");
	register u32 ecx asm ("ecx") = in_ecx;
	register u32 edx asm ("edx");

	asm volatile ("cpuid"
		      : "+r" (eax), "=r" (ebx), "+r" (ecx), "=r" (edx)
		      :
		      :);

	if (out_eax) {
		*out_eax = eax;
	}

	if (out_ebx) {
		*out_ebx = ebx;
	}

	if (out_ecx) {
		*out_ecx = ecx;
	}

	if (out_edx) {
		*out_edx = edx;
	}
}

static inline void xsave(u64 *buffer)
{
	/*
	 * Clear XSTATE_BV and XCOMP_BV and bytes 23:8 in XSAVE header that
	 * starts at offest 512.
	 */
	buffer[64] = 0;
	buffer[65] = 0;
	buffer[66] = 0;

	asm volatile ("mov $0xffffffff, %%eax\n\t"
		      "mov $0xffffffff, %%edx\n\t"
		      "xsave %0"
		      : "=m" (*buffer)
		      :
		      : "eax", "edx");
}

static inline void xrestore(u64 *buffer)
{
	asm volatile ("mov $0xffffffff, %%eax\n\t"
		      "mov $0xffffffff, %%edx\n\t"
		      "xrstor %0"
		      : "=m" (*buffer)
		      :
		      : "%eax", "%edx");
}

#endif /* LIBPATCH_ARCH_INTERNAL_H */
