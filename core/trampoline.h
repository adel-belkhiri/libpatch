#ifndef LIBPATCH_CORE_TRAMPOLINE_H
#define LIBPATCH_CORE_TRAMPOLINE_H

#include "libpatch/patch.h"
#include "trampoline-arch.h"

enum pattern_slot_type {
	PATTERN_FIX,
	PATTERN_ANY,
};

struct pattern_slot {
	enum pattern_slot_type type;
	u8                     byte;
};

struct jmp_pattern {
	struct pattern_slot slots[JMP_PATTERN_SLOT_CNT];
};

extern patch_err init_trampoline(void);
extern void fini_trampoline(void);

extern patch_err acquire_trampoline(void *base, struct jmp_pattern *pat, size_t size, size_t align, uptr *wr, uptr *ex);
extern patch_err release_trampoline(void *at_ex, size_t size);

#endif
