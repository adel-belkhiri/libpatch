/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_PATCH_H
#define LIBPATCH_PATCH_H

#include <stddef.h>
#include <stdint.h>

#include <libpatch/compat.h>

typedef enum patch_status {
        PATCH_BUG = -1,
        PATCH_OK,
        PATCH_ERR_ABI,
        PATCH_ERR_BAD_REF,
        PATCH_ERR_DISASM,
	PATCH_ERR_EXEC_MODEL_VIOLATION,
        PATCH_ERR_FAIL,
        PATCH_ERR_GC,
        PATCH_ERR_INVAL,
        PATCH_ERR_LOCATION,
        PATCH_ERR_NOT_SUP,
        PATCH_ERR_SYS,
        PATCH_NOP,
	PATCH_ERR_INIT,
} patch_status;

libpatch_static_assert(sizeof(enum patch_status) == sizeof(int),
		       "Wrong assumption about enum patch_status size",
		       wrong_assumption_about_enum_patch_status_size);

struct patch_error {
	enum patch_status    code;
	const char          *origin;
	const char          *irritant;
	const char          *message;
	struct patch_error  *next;
};

#if __x86_64__
#  include <libpatch/x86_64/patch.h>
#else
#  errror "architecture not supported"
#endif

#ifdef __unix__
#  define PATCH_ABI_OS PATCH_ABI_SYSV
#endif

#define PATCH_GC_PATCH         (1 << 0)
#define PATCH_GC_DFUNC         (1 << 1)
#define PATCH_GC_OLX           (1 << 2)
#define PATCH_GC_ALL           0xFFFFFFFFFFFFFFFF

#define PATCH_GC_PATCH_SYNC    (1 << 0)

#define PATCH_REGS_ALL         0xFFFFFFFFFFFFFFFF

/*
 * Convenience register sets for struct patch_probe::{read,write,clobber}_registers.
 *
 * The probe must declare every register its compiled callback touches, just as
 * it must already declare AVX/extended state for xsave to protect it.  In
 * particular, whether the SSE bit (PATCH_REGS_X86_64_SSE, the xmm0-7 registers)
 * is present in the union of the three masks decides whether the generic handler
 * saves/restores xmm0-7 around the callback.  (The xmm0-7 save is also forced
 * back on whenever the broader extended state triggers xsave, since the xsave
 * path relies on the xmm0-7 save slot.)
 *
 *   PATCH_REGS_GP_ONLY - general-purpose registers only.  The callback is
 *                        guaranteed SSE-free (e.g. compiled -mgeneral-regs-only),
 *                        so the handler skips the xmm0-7 save/restore.
 *   PATCH_REGS_GP_XMM  - general-purpose registers plus xmm0-7.  The handler
 *                        saves/restores xmm0-7 (the historical default).
 *   PATCH_REGS_ALL     - every register, including the broader extended state;
 *                        the handler performs a full xsave/xrstor.
 *
 * Declaring PATCH_REGS_GP_ONLY for a callback whose machine code actually uses
 * xmm silently corrupts the application's xmm0-7.
 */
#define PATCH_REGS_GP_ONLY     ((1ULL << PATCH_ARCH_GREGS_COUNT) - 1)
#define PATCH_REGS_GP_XMM      (PATCH_REGS_GP_ONLY | PATCH_REGS_X86_64_SSE)

#define PATCH_SYSTEM_STACK      ((patch_stack_t)NULL)

#define PATCH_DUMP_CONST          (1 << 0)
#define PATCH_DUMP_DISASM         (1 << 1)
#define PATCH_DUMP_DWARF          (1 << 2)
#define PATCH_DUMP_GLOBAL         (1 << 3)
#define PATCH_DUMP_OLX            (1 << 4)
#define PATCH_DUMP_WXE            (1 << 5)
#define PATCH_DUMP_PATCH          (1 << 6)
#define PATCH_DUMP_TRAMPOLINE     (1 << 7)
#define PATCH_DUMP_EVERYTHING     0xFFFFFFFFFFFFFFFF

typedef uint64_t patch_t;
typedef uint64_t patch_task_t;
typedef uint64_t patch_stack_t;

enum patch_location_type {
        PATCH_LOCATION_ADDRESS,
        PATCH_LOCATION_RANGE,
        PATCH_LOCATION_NEIGHBOURHOOD,
        PATCH_LOCATION_SEQUENCE,
};

libpatch_static_assert(sizeof(enum patch_location_type) == sizeof(int),
		       "Wrong assumption about enum patch_location_type size",
		       wrong_assumption_about_enum_patch_location_type_size);

enum patch_location_direction {
        PATCH_LOCATION_FORWARD,
        PATCH_LOCATION_BACKWARD,
};

libpatch_static_assert(sizeof(enum patch_location_direction) == sizeof(int),
		       "Wrong assumption about enum patch_location_direction size",
		       wrong_assumption_about_enum_patch_location_direction_size);

enum patch_location_algorithm {
        PATCH_LOCATION_FIRST,
};

libpatch_static_assert(sizeof(enum patch_location_algorithm) == sizeof(int),
		       "Wrong assumption about enum patch_location_algorithm size",
		       wrong_assumption_about_enum_patch_location_algorithm_size);

struct patch_location {
        enum patch_location_type      type;
        enum patch_location_direction direction;
        enum patch_location_algorithm algorithm;
        union {
                uintptr_t address;
                struct {
                        uintptr_t lower;
                        uintptr_t upper;
                } range;
                struct {
                        uintptr_t lower;
                        uintptr_t around;
                        uintptr_t upper;
                } neighbourhood;
                struct {
                        uintptr_t *addresses;
			size_t     count;
                } sequence;
        };
};

struct patch_location_result {
        uintptr_t           candidate;
        struct patch_error *error;
};

libpatch_static_assert(sizeof(struct patch_location_result) ==
		       2 * sizeof(uintptr_t),
		       "Wrong size of struct patch_location_result",
		       wrong_size_of_struct_patch_location_result);

struct patch_location_results {
        struct patch_location_result *results;
        size_t                        count;
};

struct patch_exec_context {
        patch_reg  program_counter;
        patch_reg  stack_pointer;
        patch_reg  general_purpose_registers[PATCH_ARCH_GREGS_COUNT];
        void      *user_data;
        void      *extended_states;
        patch_reg  status_register;
};

struct patch_probe {
        uint64_t  read_registers;
        uint64_t  write_registers;
        uint64_t  clobber_registers;
        void     *user_data;
        void    (*free_user_data)(void *user_data);
        void    (*procedure)(struct patch_exec_context *ctx,
			     uint8_t post_or_ret);
};

enum patch_exec_model_type {
        PATCH_EXEC_MODEL_PROBE,
        PATCH_EXEC_MODEL_PROBE_AROUND,
        PATCH_EXEC_MODEL_PROBE_RETURN,
};

libpatch_static_assert(sizeof(enum patch_exec_model_type) == sizeof(int),
		       "Wrong assumption about enum patch_exec_model_type size",
		       wrong_assumption_about_enum_patch_exec_model_type_size);

struct patch_exec_model {
        enum patch_exec_model_type type;
        union {
                struct patch_probe probe;
        };
};

enum patch_state {
	PATCH_DISABLED,
	PATCH_ENABLED,
};

libpatch_static_assert(sizeof(enum patch_state) == sizeof(int),
		       "Wrong assumption about enum patch_state size",
		       wrong_assumption_about_enum_patch_state_size);

struct patch_canonical_location {
	const char *module;
	const char *function;
	uint64_t    instruction_offset;
};

enum patch_option_type {
	PATCH_OPT_HASHMAP_POW2,
	PATCH_OPT_PANIC_HOOK,
	PATCH_OPT_DEBUG_PATH,
	PATCH_OPT_ENABLE_WXE,
};

libpatch_static_assert(sizeof(enum patch_option_type) == sizeof(int),
		       "Wrong assumption about enum patch_option_type size",
		       wrong_assumption_about_enum_patch_option_type_size);

struct patch_option {
	union {
		enum patch_option_type type;
		uint64_t               libpatch_pad;
	};
	union {
		uint64_t    hashmap_pow2;
		void      (*panic_hook)(const char *file,
					int linum,
					const char *func_name);
		const char *debug_path;
		uint8_t     enable_wxe;
	};
};

libpatch_static_assert(sizeof(struct patch_option) ==
		       2 * sizeof(uint64_t),
		       "Wrong sizeof struct patch_option",
		       wrong_sizeof_struct_patch_option);

enum patch_dump_fmt {
	PATCH_DUMP_FMT_TEXT,
};

libpatch_static_assert(sizeof(enum patch_dump_fmt) == sizeof(int),
		       "Wrong assumption about enum patch_dump_fmt size",
		       wrong_assumption_about_enum_patch_dump_fmt_size);

enum patch_trap_policy {
	PATCH_TRAP_POLICY_ALLOW,
	PATCH_TRAP_POLICY_FORBID,
	PATCH_TRAP_POLICY_FORCE,
};

libpatch_static_assert(sizeof(enum patch_trap_policy) == sizeof(int),
		       "Wrong assumption about enum patch_trap_policy size",
		       wrong_assumption_about_enum_patch_trap_policy_size);

enum patch_abi {
        PATCH_ABI_SYSV,
};

libpatch_static_assert(sizeof(enum patch_abi) == sizeof(int),
		       "Wrong assumption about enum patch_abi size",
		       wrong_assumption_about_enum_patch_abi_size);

#define LIBPATCH_SIZEOF_PATCH_ATTR		\
	(sizeof(unsigned int) +			\
	 sizeof(enum patch_trap_policy) +	\
	 sizeof(enum patch_abi) +		\
	 sizeof(enum patch_state))

typedef union {
	char     bytes[LIBPATCH_SIZEOF_PATCH_ATTR];
	uint64_t align;
} patch_attr;

libpatch_static_assert(_Alignof(patch_attr) == _Alignof(uint64_t),
		       "Bad alignment of patch_attr",
		       bad_alignment_of_patch_attr);

libpatch_static_assert(sizeof(patch_attr) == LIBPATCH_SIZEOF_PATCH_ATTR,
		       "Bad sizeof of patch_attr",
		       bad_sizeof_of_patch_attr);


extern patch_status patch_last_error(struct patch_error *error);

extern patch_status patch_init(const struct patch_option *options, size_t count);

extern patch_status patch_fini(void);

extern patch_status patch_configure(const struct patch_option *option);

extern patch_status patch_attr_init(patch_attr *attr, size_t size);

extern patch_status patch_attr_fini(patch_attr *attr);

extern patch_status patch_attr_set_abi(patch_attr *attr, enum patch_abi abi);

extern patch_status patch_attr_set_trap_policy(patch_attr *attr, enum patch_trap_policy policy);

extern patch_status patch_attr_set_initial_state(patch_attr *attr, enum patch_state state);

extern patch_status patch_make(const struct patch_location *location,
			       const struct patch_exec_model *execution_model,
			       const patch_attr *attr,
			       patch_t *patch,
			       struct patch_location_results *results);

extern patch_status patch_drop(patch_t patch);

extern patch_status patch_drop_all(void);

extern patch_status patch_drop_location_results(struct patch_location_results *results);

extern patch_status patch_enable(patch_t patch);

extern patch_status patch_enable_all(void);

extern patch_status patch_disable(patch_t patch);

extern patch_status patch_disable_all(void);

extern patch_status patch_state(patch_t patch,
				enum patch_state *current_state,
				enum patch_state *next_state);

extern patch_status patch_address(patch_t patch,
				  uintptr_t *address);

extern patch_status patch_olx(patch_t patch,
			      uintptr_t *address,
			      size_t *size);

extern patch_status patch_olx_original_pc(uintptr_t olx_pc,
					  uintptr_t *address);

extern patch_status patch_canon(patch_t patch,
				struct patch_canonical_location *canon);

extern patch_status patch_commit(void);

extern patch_status patch_gc(uint64_t systems, uint64_t policies);

extern patch_status patch_unwind(size_t index);

extern patch_status patch_stack_index(patch_stack_t stack, size_t *index);

extern patch_status patch_this_task(patch_task_t *task);

extern patch_status patch_make_stack(patch_stack_t *stack);

extern patch_status patch_drop_stack(patch_stack_t stack);

extern patch_status patch_switch_stack(patch_stack_t stack);

extern patch_status patch_migrate_stack(patch_stack_t stack, patch_task_t to);

extern patch_status patch_current_stack(patch_stack_t *stack);

/* Introspection. */
extern patch_status patch_dump(uint64_t systems, int fd,
			       enum patch_dump_fmt format);

extern patch_status patch_dump_to_file(uint64_t systems, const char *path,
				       enum patch_dump_fmt format);

#endif
