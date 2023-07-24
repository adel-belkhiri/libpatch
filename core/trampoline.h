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
	u8                     any_of[256];
	size_t                 bytes_cnt;
	enum byte_pattern_type type;
};

struct jmp_pattern {
	struct byte_pattern bytes[ARCH_JMP_PATTERN_BYTE_CNT];
};

/*
 * NOTE!  Do not re-order members of this struct!
 */
struct trampoline_info {
	u8            has_post_probe:1;
	u8            read_extended_states:1;
	u8            write_extended_states:1;
	u8            clobber_extended_states:1;
	u8            touch_extended_states:1;
	u8            k;
	void         (*probe)(struct patch_exec_context *, u8);
	void         *user_data;
	uptr          olx_addr;
	uptr          real_pc;
} __packed;


extern patch_status init_trampoline(void);
extern void fini_trampoline(void);

extern bool set_trampoline_handler(uint tag, uptr addr);
extern bool offset_to_trampoline_handler(void *from, uint tag, ptrdiff_t *off);

extern bool acquire_trampoline(size_t padding, void *base, struct jmp_pattern *pat, uptr *wr, uptr *ex);
extern void release_trampoline(void *at_ex);

extern void dump_trampoline(FILE *fp);



#endif
