#ifndef LIBPATCH_CORE_INTERNAL_H
#define LIBPATCH_CORE_INTERNAL_H

#include <capstone/capstone.h>

#include "internal-arch.h"

#include "libpatch/patch.h"

#include "mem/alloc.h"
#include "mem/allocator.h"
#include "utils/list.h"

#ifdef DEBUG
#  define INIT_ERR(var) ({ var = PATCH_BUG; })
#  define RETURN_ERR_PRIMITIVE(var, val) ({ typeof(val) var = val; assert(var >= PATCH_OK); return var; })
#  define RETURN_ERR(val) RETURN_ERR_PRIMITIVE(MAKE_ID(check_err_), val)
#else
#  define INIT_ERR(var) do { } while (0)
#  define RETURN_ERR(val) do { return val; } while(0)
#endif

struct patch_tp {
	void           *user_data; /*< User data passed to context.              */
	patch_probe     probe;	   /*< Probe to be call at tracepoint.           */
	uintptr_t       addr;	   /*< Where to install the tracepoint.          */
	size_t          func_off;  /*< Patch instruction offset in function.     */
	size_t          insns_cnt; /*< Instruction count in function.            */
	cs_insn        *insns;     /*< Instructions of function.                 */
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

struct olx_entry {
	struct {
		uptr   begin;
		size_t size;
	} __aligned(64);

	/* Align to avoid false sharing. */
	u64    ref_cnt;
};

static inline struct olx_entry *copy_olx_entry(struct olx_entry *entry)
{
	++entry->ref_cnt;

	return entry;
}

struct patch_struct {
	struct list_head node;
	struct patch_struct_arch arch;
	patch_probe probe;
	void *user_data;
	struct olx_entry *olx_entry;
	uptr trampoline_region;
	size_t orig_insns_count;
	u16 trampoline_region_size;
	u16 trampoline_entry_offset;
	struct patch_insn orig_insns[MAX_REGION_INSN];
};

struct patch_struct_mini {
	patch_probe probe;
	void *user_data;
	struct olx_entry *olx_entry;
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

extern csh disassembler;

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

extern patch_err make_patch_arch(const struct patch_tp *tp, struct patch_struct *patch);
extern int drop_patch_arch(struct patch_struct *patch);

extern void libpatch_generic_trampoline(void);
extern void libpatch_generic_trampoline_post(void);

extern uintptr_t dynamic_tp_entry(struct patch_probe_context *ctx);

extern patch_err disasm_at(uptr func_addr, uptr patch_addr, size_t *insn_offset, cs_insn **insns, size_t *insns_cnt);

/* OLX */
extern patch_err init_olx(void);
extern void fini_olx(void);
extern struct olx_entry *make_olx_entry(size_t size);
extern void drop_olx_entry(struct olx_entry *entry);
extern void *get_tls_olx(void);

#endif
