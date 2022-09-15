#ifndef LIBPATCH_CORE_TRAMPOLINE_H
#define LIBPATCH_CORE_TRAMPOLINE_H

enum byte_pattern_type {
	PATTERN_FIX,
	PATTERN_ANY,
};

struct byte_pattern {
	u8                     any_of[256];
	size_t                 bytes_cnt;
	enum byte_pattern_type type;
};

struct jmp_pattern {
	struct byte_pattern bytes[ARCH_JMP_PATTERN_BYTE_CNT];
};

extern patch_err init_trampoline(void);
extern void fini_trampoline(void);

extern bool set_trampoline_handler(uint tag, uptr addr);
extern bool offset_to_trampoline_handler(void *from, uint tag, ptrdiff_t *off);

extern patch_err acquire_trampoline(size_t padding, void *base, struct jmp_pattern *pat, uptr *wr, uptr *ex);
extern patch_err release_trampoline(void *at_ex);

#endif
