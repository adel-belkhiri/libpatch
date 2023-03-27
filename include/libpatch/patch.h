/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_PATCH_H
#define LIBPATCH_PATCH_H

#include <stddef.h>
#include <stdint.h>

typedef enum patch_err {
	PATCH_BUG = -1,		/*< Internal use only.	        */
	PATCH_OK,
	PATCH_EINVAL,		/*< Invalid arguments passed.   */
	PATCH_ENOTSUP,		/*< Operation not supported.    */
	PATCH_EFINI,		/*< Error while finalization.   */
	PATCH_EFAIL,		/*< Fail to patch.	        */
	PATCH_ESYS,		/*< System error.	        */
	PATCH_ECONF,		/*< Error while configuring.    */
	PATCH_ENEXIST,		/*< Patch does not exist.       */
	PATCH_EEXIST,		/*< Patch already exist.        */
	PATCH_EDISASM,		/*< Disassembler error.	        */
	PATCH_EDWARF,		/*< Dwarf error.                */
	PATCH_EINIT,		/*< Library is not initialiezd. */
	PATCH_ETRAMP,           /*< Trampoline [de]allocation.  */
	PATCH_EGC,		/*< Garbage collecot process.   */
} patch_err;

#if __x86_64__
#  include <libpatch/x86_64/patch.h>
#endif

/*
 * Operation flags.
 */
#define PATCH_FENTRY                 (1 << 0x0)
#define PATCH_POST_PROBE             (1 << 0x1)

/**
 * Garbage collector.
 *
 * PATCH_GC_PFLOW: Reclaim patch flow nodes.
 * PATCH_GC_DFUNC: Reclaim disassembled functions.
 * PATCH_GC_OLX: Reclaim unused pages of the OLX allocators.
 * PATCH_GC_ALL: Reclaim everything.
 */
#define PATCH_GC_PFLOW               (1 << 0x0)
#define PATCH_GC_DFUNC               (1 << 0x1)
#define PATCH_GC_OLX                 (1 << 0x2)
#define PATCH_GC_ALL                 0xFFFFFFFFFFFFFFFF

/**
 * Garbage collector policies.
 *
 * PATCH_GC_PFLOW_SYNC: Busy loop until all pflow can be reclaimed.
 */
#define PATCH_GC_PFLOW_SYNC          (1 << 0x0)

/**
 * Coroutines.
 *
 * PATCH_COROUTINE_MAIN: Represent the original main thread.
 */
#define PATCH_COROUTINE_MAIN NULL

typedef struct patch_result {
	void       *data;
	uint64_t    cookie;
	patch_err   error;
} patch_result;

struct patch_probe_context {
	patch_reg pc;				   /*< Program counter.		  */
	patch_reg sp;				   /*< Stack pointer.		  */
	patch_reg gregs[PATCH_ARCH_GREGS_COUNT];   /*< General purpose registers. */
	void *user_data;			   /*< Custom user data.	  */
	void *extended_states;
	patch_reg status;			   /*< Flags register.		  */
};

typedef void (*patch_probe)(struct patch_probe_context *ctx, _Bool post_or_ret);

typedef enum patch_opt_choice {
	PATCH_OPT_HASHMAP_POW2_SIZE, /*< Power of two for the size of hashmaps.           */
	PATCH_OPT_PANIC_HOOK,	     /*< Install panic hook.			          */
	PATCH_OPT_SIGILL_BOOLEAN,    /*< Use SIGILL instead of SIGTRAP (e.g. under GDB).  */
	PATCH_OPT_DEBUG_PATH_STR,    /*< Where to find .debug file (.gnu_debuglink).      */
	PATCH_OPT_WXE_BOOLEAN,       /*< Enable mitigation of W^X protection.             */
	PATCH_OPT_FILTER_MODULE_STR, /*< Resolve symbols of module matching this filter.  */
} patch_opt_choice;

typedef struct patch_opt {
	enum patch_opt_choice what;
	union {
		_Bool    boolean;
		long int number;
		size_t	   size;
		uint8_t	     u8;
		uint16_t    u16;
		uint32_t    u32;
		uint64_t    u64;
		float	    f32;
		double	    f64;
		void	   *ptr;
		void       *hook;
		const char *str;
	};
} patch_opt;

typedef struct patch_addr {
	const char *func_sym;
	union {
		size_t    insn_offset;
		uintptr_t patch_addr;
	};
} patch_addr;

typedef enum patch_op_type {
	PATCH_OP_INSTALL,
	PATCH_OP_UNINSTALL,
} patch_op_type;

typedef struct patch_op {
	patch_op_type type;	  /*< What's the operation.                                   */
	patch_addr    addr;	  /*< Address where to apply the operation.                   */
	patch_probe   probe;      /*< Probe executed before the execution of the OLX buffer.  */
	void	     *user_data;  /*< User data for @probe and @post_probe.                   */
	void        (*free_user)(void*);
	uint64_t      cookie;	  /*< Unique cookie for referencing the operation.            */
	void         *data;	  /*< User data for this operation.  Can be useful in result. */
} patch_op;

/**
 * patch_init() - Initialize libpatch before doing anything else.
 *
 * @opts:  Some options to configure.
 *
 * @opts_cnt:  Number of options in @opts.
 *
 * Return:
 *
 * %PATCH_OK if initialization succeeded.
 *
 * %PATCH_ECONF if there was a configuration error dues to @opts.
 *
 * NOTE: Options unsupported by the library are silently ignored.
 */
extern patch_err patch_init(const patch_opt *opts, size_t opts_cnt);

/**
 * patch_configure() - Configure at runtime the library.
 *
 * @opt: Option to configure.
 *
 * Return:
 *
 * %PATCH_OK if configuration was applied.
 *
 * %PATCH_ENOTSUP if @opt is not supported.
 *
 * %PATCH_ECONF if @opt can not be changed at runtime.
 */
extern patch_err patch_configure(const patch_opt *opt);

/**
 * patch_fini() - Finish using libpatch.
 *
 * Return: %PATCH_OK if finalization succeeded.
 */
extern patch_err patch_fini(void);

/**
 * patch_queue() - Queue operation.
 *
 * @flags:  Modify the behavior of the operation.  See PATCH_Q* constants.
 * @op:	    Operation to enqueue.
 *
 * Return:
 *
 * %PATCH_OK: The operation has been scheduled and @op->cookie was written to.
 *
 * Many thing can fail here.  Lookups for the error code or enable tracing.
 */
extern patch_err patch_queue(uint64_t flags, patch_op *op);

/**
 * patch_cancel() - Cancel a pending tracepoint operation.
 *
 * @cookie: The cookie obtains with patch_queue().
 *
 * Return:
 *
 * %PATCH_OK if the pending operation was canceled.
 *
 * %PATCH_EINVAL if no pending operation has @cookie.
 */
extern patch_err patch_cancel(uint64_t cookie);

/**
 * patch_uninstall_all() - Uninstall all patches.
 *
 * Return:
 *
 * %PATCH_OK if all patches have been uninstalled.
 *
 * Otherwise, an error from patch_commit() is returned.
 */
extern patch_err patch_uninstall_all(void);

/**
 * patch_commit() - Commit all pending operations.
 *
 * @results:	   Pointer filled with operations that has failed.
 * @results_count: Number of operations failed in @results.
 *
 * Return:
 *
 * %PATCH_OK: If all operations were commited.
 *
 * %PATCH_EFAIL: If at least one operation has failed. *@results should be
 * freed with patch_free_results() after handling of error.
 */
extern patch_err patch_commit(patch_result **results, size_t *results_count);

/**
 *
 * patch_free_results() - Free memory of results from patch_commit().
 *
 * @results:  Results to free.
 *
 * @results_cnt: Size of @results.
 *
 * Return: %PATCH_OK.
 */
extern patch_err patch_drop_results(patch_result *results, size_t results_cnt);

/**
 * patch_gc() -	Garbage collect memory used by patches.
 *
 * @what: What to reclaim.
 *
 * @policies: How to reclaim.
 *
 * Return:
 *
 * %PATCH_OK: Garbage collection was correcty done.
 *
 * %PATCH_ESYS: System error while trying to garbage collect.
 *
 * %PATCH_EGC: Error in garbage collector sub-process.
 *
 * NOTE: Error in the GC are only for PATCH_GC_PFLOW.
 */
extern patch_err patch_gc(uint64_t what, uint64_t policies);


/* The following functions act on the calling thread. */

/**
 * patch_unwind() - Unwind the current internal thread stack.
 *
 * @at: Index at which to unwind the stack.
 *
 * The index is zero based.  Zero being unwind everything.
 *
 * This function is intended to be used by instrumenters that hijack runtime
 * unwinding of the stack.  Things such as setjmp/longjmp and throw/catch have
 * to be wrapped by the instrumenter that should notify libpatch of the
 * unwinding.  It's thus important to synchronize the instrumenter stack with
 * the libpatch internal stack.
 *
 * Return:
 *
 * %PATCH_OK: If the unwinding was done.
 *
 * %PATCH_EFAI: If @at is too huge.
 */
extern patch_err patch_unwind(size_t at);

typedef void *patch_coroutine_t;

/**
 * patch_make_coroutine() - Create a handle for a new coroutine.
 *
 * @handle: Pointer filled with a handle for a new coroutine.
 *
 * Return:
 *
 * Always returns %PATCH_OK.
 */
extern patch_err patch_make_coroutine(patch_coroutine_t *handle);

/**
 * patch_switch_coroutine() - Notify libpatch about switch of coroutine.
 *
 * @handle: Handle of the coroutine to switch to.
 *
 * Return:
 *
 * %PATCH_OK: If the switch was made.
 *
 * %PATCH_EINVAL: If @handle is not a valid.
 *
 * NOTE: After that call, the current coroutine of the thread is the one
 * identified by @handle.
 */
extern patch_err patch_switch_coroutine(patch_coroutine_t handle);

/**
 * patch_switch_coroutine() - Drop a coroutine.
 *
 * @handle: Handle of the coroutine to drop.
 *
 * Return:
 *
 * %PATCH_OK: If the coroutine was freed.
 *
 * %PATCH_EINVAL: If @handle is not a valid.
 *
 * NOTE: If dropping the current coroutine, then libpatch will switch to the
 * default stack, that is the one for real thread from the view of the kernel.
 */
extern patch_err patch_drop_coroutine(patch_coroutine_t handle);

#endif
