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

/* Only for audited GPR-only PROBE / PROBE_AROUND callbacks. See patch_make(3). */
extern patch_status patch_make_gpr(const struct patch_location *location,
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

/*
 * Like patch_olx_original_pc(), for any PC inside an OLX buffer rather than
 * only the first byte of a relocated instruction: *ADDRESS is the original
 * address of the last region instruction whose relocated code starts at or
 * before OLX_PC (the region head for code that precedes it).  For the return
 * address of a call executed in the OLX, that is an instruction of the same
 * region, so of the same function.
 *
 * Returns PATCH_OK on a match, and PATCH_NOP, leaving *ADDRESS untouched, when
 * no OLX buffer contains OLX_PC, when ADDRESS is NULL or before patch_init().
 * It never records an error and keeps the thread's last error, so it may run
 * between a failing libpatch call and patch_last_error().
 *
 * A PC in a trampoline is not in an OLX buffer.  In particular, under a CET
 * shadow stack a relocated direct call runs from a call landing pad in a
 * trampoline, and its return address is not mapped (PATCH_NOP).
 *
 * Cost and reentrancy: the lookup reads under the liburcu-bp read-side lock.
 * On a thread already registered as a reader -- by patch_register_thread() or
 * by any earlier libpatch call that took that lock -- it takes no lock,
 * neither allocates nor frees, makes no system call and is async-signal-safe,
 * so an allocator or a signal handler may call it.  On a thread's first use,
 * liburcu-bp registers the thread lazily: it blocks signals, takes two
 * mutexes, may map a new registry chunk and calls pthread_setspecific(), which
 * allocates when the reader key is not one of the first ones.  When
 * liburcu-bp was loaded by dlopen(), the thread's first access to its TLS may
 * allocate too.  Call patch_register_thread() first on any thread where that
 * is not acceptable.
 */
extern patch_status patch_olx_origin(uintptr_t olx_pc,
				     uintptr_t *address);

/*
 * Register the calling thread as a libpatch RCU reader, so that later
 * patch_olx_origin() calls on it take no lock and do not allocate.  Optional:
 * a thread is otherwise registered lazily by its first such call.  Idempotent
 * and usable before patch_init(); it keeps the thread's last error.  Call it
 * at thread start, outside signal handlers and allocators: it has the cost of
 * a first use, described above.  The registration ends with the thread.
 */
extern patch_status patch_register_thread(void);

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
