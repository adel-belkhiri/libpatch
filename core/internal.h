#ifndef LIBPATCH_CORE_INTERNAL_H
#define LIBPATCH_CORE_INTERNAL_H

#include <capstone/capstone.h>

#include "internal-arch.h"

#include "libpatch/patch.h"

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
	patch_probe_t   probe;	   /*< Probe to be call at tracepoint.           */
	uintptr_t       addr;	   /*< Where to install the tracepoint.          */
	const char     *func;	   /*< Function symbol.                          */
	size_t          func_off;  /*< Instruction offset in function.           */
	size_t          insns_cnt; /*< Instruction count in function.            */
	cs_insn        *insns;     /*< Instructions of function.                 */
};

/*
 *  We don't use cs_insn directly because of its enormous size.
 */
#define MAX_INSN_SIZE 16
struct patch_insn {
	cs_detail *detail;
	u64 address;
	u16 size;
	u8  bytes[MAX_INSN_SIZE];
	u8  olx_offset;		/* This limit the size of the OLX buffer. */
};

struct patch_struct {
	struct list_head node;
	struct patch_struct_arch arch;
	patch_probe_t probe;
	void *user_data;
	uptr olx_entry;
	uptr trampoline_region;
	size_t orig_insns_count;
	u16 trampoline_region_size;
	u16 trampoline_entry_offset;
	struct patch_insn orig_insns[MAX_REGION_INSN];
};

struct patch_struct_mini {
	patch_probe_t probe;
	void *user_data;
	uptr olx_entry;
};

static inline void copy_patch_insn(struct patch_insn *pinsn, cs_insn *cinsn)
{
	assert(cinsn && cinsn->size <= MAX_INSN_SIZE);

	pinsn->detail  = cinsn->detail;
	pinsn->address = cinsn->address;
	pinsn->size    = cinsn->size;

	memcpy(pinsn->bytes, cinsn->bytes, cinsn->size);

	/* Takes ownership of detail. */
	cinsn->detail = NULL;
}

static inline void drop_patch_insn(struct patch_struct *patch)
{
	/* CAUTION: capstone could use another allocator? */
	for (size_t i=0; i<patch->orig_insns_count; ++i) {

		struct patch_insn *insn = &patch->orig_insns[i];

		if (insn->detail) {
			free(insn->detail);
		}
	}
}

#define for_each_orig_patch_insn(it, patch)				\
	for (size_t it=0; it<(patch)->orig_insns_count; ++it)

extern csh disassembler;

extern patch_err_t patch_init_arch(void);
extern void patch_fini_arch(void);

extern void add_generic_trampoline_arch(uptr at);

extern void patch_begin_arch(void);
extern void patch_arch(struct patch_struct *patch);
extern void patch_end_arch(void);

extern void unpatch_begin_arch(void);
extern void unpatch_arch(struct patch_struct *patch);
extern void unpatch_end_arch(void);

extern patch_err_t make_patch_arch(const struct patch_tp *tp, struct patch_struct *patch);
extern int drop_patch_arch(struct patch_struct *patch);

extern void libpatch_generic_trampoline(void);

extern uintptr_t dynamic_tp_entry(struct patch_probe_context *ctx);

extern patch_err_t resolve_addr(uptr addr, const char **func_name, size_t *insn_offset, cs_insn **insns, size_t *insns_cnt);
extern patch_err_t resolve_function_insn(const char *func_name, size_t insn_offset, uptr *addr, cs_insn **insns, size_t *insns_cnt);

#endif
