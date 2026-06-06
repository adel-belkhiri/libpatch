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
/*
 * Set when the probe declares no SSE registers (PATCH_REGS_X86_64_SSE) in any of
 * its read/write/clobber masks, i.e. its callback is SSE-free: the generic
 * handler may then skip the save/restore of xmm0-7.  Never set together with
 * TRAMPOLINE_DO_XSAVE: the do_xsave path restores xmm0 from the xmm0-7 save
 * slot, which only exists when this bit is clear (see the guard in
 * patch_probe_descriptor_states_for).  Keep this value in sync with the
 * immediate used by generic-handlers.S (test $0x8, %r15b).
 */
#define TRAMPOLINE_SKIP_XMM         (1 << 3)

extern patch_status init_trampoline(void);
extern void fini_trampoline(void);

extern bool acquire_trampoline(size_t padding, void *base, const struct jmp_pattern *pat, uptr *wr, uptr *ex);

extern bool acquire_any_trampoline(size_t padding, void *base, uptr *wr, uptr *ex);

extern void release_trampoline(void *at_ex);

extern void dump_trampoline(FILE *fp);

#endif
