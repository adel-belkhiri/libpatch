/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_INTERNAL_H
#define LIBPATCH_CORE_INTERNAL_H

/* Architecture dependant stuff. */
#include "arch-const.h"

#include "core/const.h"
#include "core/disasm.h"
#include "core/dwarf.h"
#include "core/err.h"
#include "core/global.h"
#include "core/olx.h"
#include "core/rseq.h"
#include "core/trampoline.h"
#include "core/wxe.h"
#include "mem/alloc.h"
#include "mem/allocator.h"
#include "utils/list.h"

#include "arch-internal.h"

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
	u16 olx_offset;
	u8  bytes[MAX_INSN_SIZE];
};

struct patch_struct {

	u64 *ref_cnt;

	struct cds_hlist_node hnode;
	struct patch_struct_arch arch;

	patch_probe probe;
	patch_probe post_probe;
	uptr post_probe_k;
	void *user_data;

	struct olx_entry olx_entry;
	struct wxe_addr patch_addr;

	uptr trampoline;
	uptr wr_trampoline;

	struct patch_insn orig_insns[MAX_REGION_INSN];
	size_t orig_insns_count;

	u16 trampoline_entry_offset;
};

static inline uptr patch_head(const struct patch_struct *patch)
{
	return cast(uptr, patch->patch_addr.wr);
}

static inline uptr patch_origin(const struct patch_struct *patch)
{
	return cast(uptr, patch->patch_addr.ex);
}

/*
 * NOTE!  Do not re-order members of this struct!
 */
struct trampoline_info {
	u16           post_probe_pc_offset;
	u16           olx_size;
	uptr          tag;
	patch_probe   probe;
	patch_probe   post_probe;
	void         *user_data;
	uptr          olx_addr;
} __packed;

static inline void copy_patch_insn(struct patch_insn *pinsn, cs_insn *cinsn)
{
	assert(cinsn && cinsn->size <= MAX_INSN_SIZE);

	pinsn->address = cinsn->address;
	pinsn->size    = cinsn->size;

	memcpy(pinsn->bytes, cinsn->bytes, cinsn->size);
}

#define for_each_orig_patch_insn(it, patch)				\
	for (size_t it=0; it<(patch)->orig_insns_count; ++it)

/*
 * Readers should hold a RCU lock.
 */
extern struct patch_struct *find_patch(uptr at, struct cds_hlist_head *map);

/* Architecture specific. */
extern patch_err patch_init_arch(const patch_opt *opts, size_t opts_cnt);
extern void patch_fini_arch(void);

extern void patch_begin_arch(void);
extern void patch_arch(struct patch_struct *patch);
extern void patch_end_arch(void);

extern void unpatch_begin_arch(void);
extern void unpatch_arch(struct patch_struct *patch);
extern void unpatch_end_arch(void);

extern patch_err make_patch_arch(struct patch_tp *tp, struct patch_struct *patch);
extern int drop_patch_arch(struct patch_struct *patch);

#endif
