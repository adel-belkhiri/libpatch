/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_ARCH_PATCH_H
#define LIBPATCH_ARCH_PATCH_H

#define PATCH_ARCH_GREGS_COUNT 15

#define PATCH_X86_64_RAX 0
#define PATCH_X86_64_RBX 1
#define PATCH_X86_64_RCX 2
#define PATCH_X86_64_RDX 3
#define PATCH_X86_64_RSI 4
#define PATCH_X86_64_RDI 5
#define PATCH_X86_64_RBP 6
#define PATCH_X86_64_R8  7
#define PATCH_X86_64_R9  8
#define PATCH_X86_64_R10 9
#define PATCH_X86_64_R11 10
#define PATCH_X86_64_R12 11
#define PATCH_X86_64_R13 12
#define PATCH_X86_64_R14 13
#define PATCH_X86_64_R15 14

/* Used for read/write/clobber of probe. */
#define PATCH_REGS_X86_64_RAX                  (1 << 0)
#define PATCH_REGS_X86_64_RBX                  (1 << 1)
#define PATCH_REGS_X86_64_RCX                  (1 << 2)
#define PATCH_REGS_X86_64_RDX                  (1 << 3)
#define PATCH_REGS_X86_64_RSI                  (1 << 4)
#define PATCH_REGS_X86_64_RDI                  (1 << 5)
#define PATCH_REGS_X86_64_RBP                  (1 << 6)
#define PATCH_REGS_X86_64_R8                   (1 << 7)
#define PATCH_REGS_X86_64_R9                   (1 << 8)
#define PATCH_REGS_X86_64_R10                  (1 << 9)
#define PATCH_REGS_X86_64_R11                  (1 << 10)
#define PATCH_REGS_X86_64_R12                  (1 << 11)
#define PATCH_REGS_X86_64_R13                  (1 << 12)
#define PATCH_REGS_X86_64_R14                  (1 << 13)
#define PATCH_REGS_X86_64_R15                  (1 << 14)
/* Excludes bit 15, shared by X87, SSE and AVX. */
#define PATCH_REGS_X86_64_GPRS                 UINT64_C(0x7fff)
#define PATCH_REGS_X86_64_X87                  (1 << 15)
#define PATCH_REGS_X86_64_SSE                  (1 << 15)
#define PATCH_REGS_X86_64_AVX                  (1 << 15)
#define PATCH_REGS_X86_64_MPX_BNDREGS          (1 << 16)
#define PATCH_REGS_X86_64_MPX_BNDCSR           (1 << 17)
#define PATCH_REGS_X86_64_AVX512_OPMASK        (1 << 18)
#define PATCH_REGS_X86_64_AVX512_ZMM_HI256     (1 << 19)
#define PATCH_REGS_X86_64_AVX512_HI16_ZMM      (1 << 20)
#define PATCH_REGS_X86_64_PKRU                 (1 << 21)
#define PATCH_REGS_X86_64_EXTENDED             0xffffffffffff0000

/*
 * Extended states.  See MANAGING STATE USING THE XSAVE FEATURE SET in Intel 64
 * and IA-32 Architectures Software Developer's Manual Volume 1: Basic
 * Architecture.
 *
 * Supervisor states:
 *
 *   - PT
 *   - PASID
 *   - CET_U
 *   - CET_S
 *   - HDC
 *   - UINTR
 *   - LBR
 *   - HWP
 */
#define PATCH_X86_64_X87_STATE                              0
#define PATCH_X86_64_SSE_STATE                              1
#define PATCH_X86_64_AVX_STATE                              2
#define PATCH_X86_64_MPX_BNDREGS_STATE                      3
#define PATCH_X86_64_MPX_BNDCSR_STATE                       4
#define PATCH_X86_64_AVX512_OPMASK_STATE                    5
#define PATCH_X86_64_AVX512_ZMM_HI256_STATE                 6
#define PATCH_X86_64_AVX512_HI16_ZMM_STATE                  7
#define PATCH_X86_64_PT_STATE                               8
#define PATCH_X86_64_PKRU_STATE                             9
#define PATCH_X86_64_PASID_STATE                            10
#define PATCH_X86_64_CET_U_STATE                            11
#define PATCH_X86_64_CET_S_STATE                            12
#define PATCH_X86_64_HDC_STATE                              13
#define PATCH_X86_64_UINTR_STATE                            14
#define PATCH_X86_64_LBR_STATE                              15
#define PATCH_X86_64_HWP_STATE                              16
#define PATCH_X86_64_AMX_TILECFG_STATE                      17
#define PATCH_X86_64_AMX_TILEDATA_STATE                     18
/* 19 .. 64 are reserved for now. */

typedef uint64_t patch_reg;

/* Can be used for x87/SSE state. */
struct patch_x86_64_legacy {
	uint16_t fcw;
	uint16_t fsw;
	uint8_t  ftw;
	uint8_t  reserved;
	uint16_t fop;
	uint32_t fip_low;
	union {
		uint16_t fcs;
		uint16_t fip_mid;
	};
	union {
		uint16_t reserved2;
		uint16_t fip_hi;
	};
	uint32_t fdp_low;
	union {
		uint16_t fds;
		uint16_t fdp_mid;
	};
	union {
		uint16_t fdp_hi;
		uint16_t reserved3;
	};
	uint32_t mxcsr;
	uint32_t mxcsr_mask;
	uint8_t mm0[10];
	uint8_t reserved4[6];
	uint8_t mm1[10];
	uint8_t reserved5[6];
	uint8_t mm2[10];
	uint8_t reserved6[6];
	uint8_t mm3[10];
	uint8_t reserved7[6];
	uint8_t mm4[10];
	uint8_t reserved8[6];
	uint8_t mm5[10];
	uint8_t reserved9[6];
	uint8_t mm6[10];
	uint8_t reserved10[6];
	uint8_t mm7[10];
	uint8_t reserved11[6];
	uint64_t xmm0[2];
	uint64_t xmm1[2];
	uint64_t xmm2[2];
	uint64_t xmm3[2];
	uint64_t xmm4[2];
	uint64_t xmm5[2];
	uint64_t xmm6[2];
	uint64_t xmm7[2];
	uint64_t xmm8[2];
	uint64_t xmm9[2];
	uint64_t xmm10[2];
	uint64_t xmm11[2];
	uint64_t xmm12[2];
	uint64_t xmm13[2];
	uint64_t xmm14[2];
	uint64_t xmm15[2];
	uint8_t reserved12[48];
	uint8_t unused[48];
} __attribute__((packed));

libpatch_static_assert(512 == sizeof(struct patch_x86_64_legacy),
		       "Wrong size of fxsave area",
		       wrong_size_of_fxsave_area);

struct patch_x86_64_xsave_header {
	uint64_t xstate_bv;
	uint64_t xcomp_bv;
	uint8_t  reserved[48];
} __attribute__((packed));

libpatch_static_assert(64 == sizeof(struct patch_x86_64_xsave_header),
		       "Wrong size of xsave header",
		       wrong_size_of_xsave_area);

struct patch_x86_64_avx {
	uint64_t ymm0[4];
	uint64_t ymm1[4];
	uint64_t ymm2[4];
	uint64_t ymm3[4];
	uint64_t ymm4[4];
	uint64_t ymm5[4];
	uint64_t ymm6[4];
	uint64_t ymm7[4];
	uint64_t ymm8[4];
	uint64_t ymm9[4];
	uint64_t ymm10[4];
	uint64_t ymm11[4];
	uint64_t ymm12[4];
	uint64_t ymm13[4];
	uint64_t ymm14[4];
	uint64_t ymm15[4];
} __attribute__((packed));

libpatch_static_assert(512 == sizeof(struct patch_x86_64_avx),
		       "Wrong size of xsave avx",
		       wrong_size_of_xsave_avx);

struct patch_x86_64_mpx_bndregs {
	uint64_t bnd0[2];
	uint64_t bnd1[2];
	uint64_t bnd2[2];
	uint64_t bnd3[2];
};

libpatch_static_assert(64 == sizeof(struct patch_x86_64_mpx_bndregs),
		       "Wrong size of xsave mpx bndregs",
		       wrong_size_of_xsave_mpx_bndregs);

struct patch_x86_64_mpx_bndcsr {
	uint64_t bndcfgu;
	uint64_t bndstatus;
};

libpatch_static_assert(16 == sizeof(struct patch_x86_64_mpx_bndcsr),
		       "Wrong size of xsave mpx bndcsr",
		       wrong_size_of_xsave_mpx_bndcsr);

struct patch_x86_64_avx512_opmask {
	uint64_t k0;
	uint64_t k1;
	uint64_t k2;
	uint64_t k3;
	uint64_t k4;
	uint64_t k5;
	uint64_t k6;
	uint64_t k7;
};

libpatch_static_assert(64 == sizeof(struct patch_x86_64_avx512_opmask),
		       "Wrong size of xsave avx512 opmask",
		       wrong_size_of_xsave_avx512_opmask);

struct patch_x86_64_avx512_zmm_hi256 {
	uint64_t zmm0[4];
	uint64_t zmm1[4];
	uint64_t zmm2[4];
	uint64_t zmm3[4];
	uint64_t zmm4[4];
	uint64_t zmm5[4];
	uint64_t zmm6[4];
	uint64_t zmm7[4];
	uint64_t zmm8[4];
	uint64_t zmm9[4];
	uint64_t zmm10[4];
	uint64_t zmm11[4];
	uint64_t zmm12[4];
	uint64_t zmm13[4];
	uint64_t zmm14[4];
	uint64_t zmm15[4];
};

libpatch_static_assert(512 == sizeof(struct patch_x86_64_avx512_zmm_hi256),
		       "Wrong size of xsave avx512 zmm hi256",
		       wrong_size_of_xsave_avx512_zmm_hi256);

struct patch_x86_64_avx512_hi16_zmm {
	uint64_t zmm16[8];
	uint64_t zmm17[8];
	uint64_t zmm18[8];
	uint64_t zmm19[8];
	uint64_t zmm20[8];
	uint64_t zmm21[8];
	uint64_t zmm22[8];
	uint64_t zmm23[8];
	uint64_t zmm24[8];
	uint64_t zmm25[8];
	uint64_t zmm26[8];
	uint64_t zmm27[8];
	uint64_t zmm28[8];
	uint64_t zmm29[8];
	uint64_t zmm30[8];
	uint64_t zmm31[8];
};

libpatch_static_assert(1024 == sizeof(struct patch_x86_64_avx512_hi16_zmm),
		       "Wrong size of xsave avx512 hi16 zmm",
		       wrong_size_of_xsave_avx512_hi16_zmm);

/* Not implemented */
struct patch_x86_64_amx_tilecfg {

};

/* Not implemented. */
struct patch_x86_64_amx_tiledata {

};

extern patch_status patch_x86_64_state_component(void *extended_states, uint8_t i, void **state, size_t *size);

static inline patch_status patch_x86_64_x87_state(void *extended_states,
						  struct patch_x86_64_legacy **state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_X87_STATE,
					    (void**)state,
					    NULL);
}

static inline patch_status patch_x86_sse_state(void *extended_states,
					       struct patch_x86_64_legacy **state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_SSE_STATE,
					    (void**)state,
					    NULL);
}

static inline patch_status patch_x86_avx_state(void *extended_states,
					       struct patch_x86_64_avx **state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_AVX_STATE,
					    (void**)state,
					    NULL);
}

static inline patch_status patch_x86_mpx_bndregs_state(void *extended_states,
						       struct patch_x86_64_mpx_bndregs **state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_MPX_BNDREGS_STATE,
					    (void**)state,
					    NULL);
}

static inline patch_status patch_x86_mpx_bndcsr_state(void *extended_states,
						      struct patch_x86_64_mpx_bndcsr **state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_MPX_BNDCSR_STATE,
					    (void**)state,
					    NULL);
}

static inline patch_status patch_x86_avx512_opmask_state(void *extended_states,
							 struct patch_x86_64_avx512_opmask **state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_AVX512_OPMASK_STATE,
					    (void**)state,
					    NULL);
}

static inline patch_status patch_x86_avx512_zmm_hi256_state(void *extended_states, struct patch_x86_64_avx512_zmm_hi256 **state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_AVX512_ZMM_HI256_STATE,
					    (void**)state,
					    NULL);
}

static inline patch_status patch_x86_avx512_hi16_zmm_state(void *extended_states, struct patch_x86_64_avx512_hi16_zmm **state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_AVX512_HI16_ZMM_STATE,
					    (void**)state,
					    NULL);
}

static inline patch_status patch_x86_64_pkru_state(void *extended_states, uint32_t *state)
{
	return patch_x86_64_state_component(extended_states,
					    PATCH_X86_64_PKRU_STATE,
					    (void**)state,
					    NULL);
}

#endif
