/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_INTERNAL_H
#define LIBPATCH_CORE_INTERNAL_H

#include "core/const.h"
#include "core/err.h"
#include "core/disasm.h"
#include "core/dwarf.h"
#include "core/olx.h"
#include "mem/alloc.h"
#include "mem/allocator.h"
#include "utils/list.h"

/* Architecture dependant stuff. */
#include "internal-arch.h"

#define INIT_ERR(var, ...)						\
	({								\
		var = PATCH_BUG;					\
		err_push(__VA_ARGS__);					\
	})

#define RESET_ERR(var, ...)			\
	({					\
		var = PATCH_BUG;		\
		err_reset();			\
		err_push(__VA_ARGS__);		\
	})

#define RETURN_ERR_PRIMITIVE(var, val)		\
	({					\
		typeof(val) var = val;		\
		assert(var >= PATCH_OK);	\
		last_err = var;			\
		return var;			\
	})
#define RETURN_ERR(val) RETURN_ERR_PRIMITIVE(MAKE_ID(check_err_), val)


struct patch_tp {
	u64             flags;      /*< Flags passed when queued.                 */
	void           *user_data;  /*< User data passed to context.              */
	patch_probe     probe;	    /*< Probe to be call at tracepoint.           */
	patch_probe     post_probe; /*< Probe to call after olx.                  */
	uptr            addr;       /*< Adress of tracepoint.                     */
	uptr            func_addr;  /*< Address of function where tracepoint is.  */
	size_t          func_off;   /*< Patch instruction offset in function.     */
	size_t          insns_cnt;  /*< Instruction count in function.            */
	cs_insn        *insns;      /*< Instructions of function.                 */
};

/*
 *  We don't use cs_insn directly because of its enormous size.
 */
#define MAX_INSN_SIZE 16
struct patch_insn {
	u64 address;
	u16 size;
	u8  bytes[MAX_INSN_SIZE];
	u8  olx_offset;		/* This limit the size of the OLX buffer. */
};

struct patch_struct {
	struct cds_list_head node;
	struct patch_struct_arch arch;
	patch_probe probe;
	patch_probe post_probe;
	uptr post_probe_k;
	void *user_data;
	struct olx_entry olx_entry;
	uptr trampoline_region;
	size_t orig_insns_count;
	u16 trampoline_region_size;
	u16 trampoline_entry_offset;
	struct patch_insn orig_insns[MAX_REGION_INSN];
};

struct patch_struct_mini {
	patch_probe      probe;
	void            *user_data;
	struct olx_entry olx_entry;
	patch_probe      post_probe;
	uptr             post_probe_k; /*< Continuation of post probe. */
};

static inline void copy_patch_insn(struct patch_insn *pinsn, cs_insn *cinsn)
{
	assert(cinsn && cinsn->size <= MAX_INSN_SIZE);

	pinsn->address = cinsn->address;
	pinsn->size    = cinsn->size;

	memcpy(pinsn->bytes, cinsn->bytes, cinsn->size);
}

static inline void drop_patch_insn(struct patch_struct *patch)
{
	/* NOP */
	(void)patch;
}

#define for_each_orig_patch_insn(it, patch)				\
	for (size_t it=0; it<(patch)->orig_insns_count; ++it)

extern patch_err patch_init_arch(const patch_opt *opts, size_t opts_cnt);
extern void patch_fini_arch(void);

extern void add_generic_trampoline_arch(uptr at);

extern struct patch_struct_mini *find_patch(uptr at);

extern void patch_begin_arch(void);
extern void patch_arch(struct patch_struct *patch);
extern void patch_end_arch(void);

extern void unpatch_begin_arch(void);
extern void unpatch_arch(struct patch_struct *patch);
extern void unpatch_end_arch(void);

extern patch_err make_patch_arch(struct patch_tp *tp, struct patch_struct *patch);
extern int drop_patch_arch(struct patch_struct *patch);

extern void generic_handler(void);
extern void generic_post_handler(void);

extern uintptr_t dynamic_tp_entry(struct patch_probe_context *ctx);


#endif
