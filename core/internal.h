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
#include "utils/list.h"

#include "begin-arch-internal.h"

#define INIT_ERR(var, ...)			\
	({					\
		var = PATCH_BUG;		\
		err_push(__VA_ARGS__);		\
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

#define MAX_INSN_SIZE 16

struct region {
	uptr   begin;
	size_t size;
};

struct patch_tp {
	u64             flags;
	void           *user_data;  /*< User data passed to context.              */
	patch_probe     probe;	    /*< Probe to be call at tracepoint.           */
	patch_probe     post_probe; /*< Probe to call after olx.                  */
	struct dfunc   *dfunc;      /*< Disassembled function.                    */
	size_t          func_off;   /*< Patch instruciton offset in function.     */
};

static inline uptr tp_origin(const struct patch_tp *tp)
{
	return tp->dfunc->insns[tp->func_off].address;
}

struct patch_struct {

	u64 ref_cnt;

	struct cds_list_head node;

	struct patch_struct_arch arch;

	uptr post_probe_k;

	struct olx_entry olx_entry;
	struct wxe_addr patch_addr;

	uptr trampoline;
	uptr wr_trampoline;

	struct patch_tp tp;
	u16 olx_offsets[MAX_REGION_INSN];
	u8 region_insns_cnt;
};

struct patch_struct_ref {
	struct cds_hlist_node hnode;
	struct patch_struct   *patch;
};

static inline cs_insn *patch_insns(const struct patch_struct *patch)
{
	return &patch->tp.dfunc->insns[patch->tp.func_off];
}

static inline cs_insn *patch_insn(const struct patch_struct *patch, size_t i)
{
	assert(i < patch->tp.dfunc->insns_cnt - patch->tp.func_off);
	return &patch_insns(patch)[i];
}

static inline uptr patch_head(const struct patch_struct *patch)
{
	return cast(uptr, patch->patch_addr.wr);
}

static inline uptr patch_origin(const struct patch_struct *patch)
{
	return cast(uptr, patch_insn(patch, 0)->address);
}

static inline size_t patch_size(const struct patch_struct *patch)
{
	size_t size = 0;
	for (size_t i=0; i<patch->region_insns_cnt; ++i){
		size += patch_insn(patch, i)->size;
	}
	return size;
}

static inline uptr patch_end(const struct patch_struct *patch)
{
	return patch_origin(patch) + patch_size(patch);
}


/*
 * NOTE!  Do not re-order members of this struct!
 */
struct trampoline_info {
	u8            olx_size;
	s16           real_pc_off;
	s16           post_probe_pc_offset;
	patch_probe   probe;
	patch_probe   post_probe;
	void         *user_data;
	uptr          olx_addr;
	uptr          tag;
} __packed;

#define for_each_orig_patch_insn(it, patch)			\
	for (size_t it=0; it<(patch)->orig_insns_count; ++it)

/*
 * Readers should hold a RCU lock.
 */
extern struct patch_struct_ref *find_patch(uptr at, struct cds_hlist_head *map);

/* Architecture specific. */
extern patch_err patch_init_arch(const patch_opt *opts, size_t opts_cnt);
extern void patch_fini_arch(void);

extern void patch_begin_arch(void);
extern void patch_arch(struct patch_struct *patch);
extern void patch_end_arch(void);

extern void unpatch_begin_arch(void);
extern void unpatch_arch(struct patch_struct *patch);
extern void unpatch_end_arch(void);

extern patch_err make_patch_arch(struct patch_struct *patch);
extern int drop_patch_arch(struct patch_struct *patch);

#include "end-arch-internal.h"

#endif
