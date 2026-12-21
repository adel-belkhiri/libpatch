#ifndef LIBPATCH_CORE_TRAMPOLINE_H
#define LIBPATCH_CORE_TRAMPOLINE_H

#include <stdio.h>

#include <libpatch/patch.h>

#include "arch/const.h"

enum byte_pattern_type {
	PATTERN_FIX,
	PATTERN_ANY,
};

struct byte_pattern {
	enum byte_pattern_type type;
	size_t                 bytes_cnt;
	u8                    *any_of;
};

struct jmp_pattern {
	struct byte_pattern bytes[ARCH_JMP_PATTERN_BYTE_CNT];
};

struct cjmp_pattern {
	u64 masks[ARCH_JMP_PATTERN_BYTE_CNT][4];
} __attribute__((aligned(64)));

#define TRAMPOLINE_DO_XSAVE         (1 << 0)
#define TRAMPOLINE_DO_XRESTORE      (1 << 1)
#define PROBE_STATE_POST            (1 << 2)
#define PROBE_STATE_GPR_ONLY        (1 << 3)

extern patch_status init_trampoline(void);
extern void fini_trampoline(void);

/* Shared by all padding and pattern retries for one patch. */
struct demand_budget {
	size_t windows_left;
	size_t maps_left;
};

/* Pass NULL to search existing pools only. */
extern bool acquire_trampoline(size_t padding, void *base,
			       const struct jmp_pattern *pat,
			       struct demand_budget *budget, uptr *wr, uptr *ex);

extern bool acquire_any_trampoline(size_t padding, void *base, uptr *wr, uptr *ex);

extern void release_trampoline(void *at_ex);

extern void dump_trampoline(FILE *fp);

#endif
