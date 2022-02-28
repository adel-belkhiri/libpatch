#ifndef LIBPATCH_PATCH_H
#define LIBPATCH_PATCH_H

#if __x86_64__
#  include <libpatch/x86_64/patch.h>
#endif

typedef struct cs_insn cs_insn;

typedef enum patch_op {
	PATCH_OP_INSTALL,
	PATCH_OP_UNINSTALL,
} patch_op_t;

typedef enum patch_err {
	PATCH_BUG = -1,         /*< Internal use only.         */
	PATCH_OK,
	PATCH_EINVAL,		/*< Invalid arguments passed.  */
	PATCH_ENOTSUP, 		/*< Operation not supported.   */
	PATCH_EFINI, 		/*< Error while finalization.  */
	PATCH_EFAIL,		/*< Fail to patch.             */
	PATCH_ESYS,             /*< System error.              */
	PATCH_EABI,		/*< ABI version not supported. */
	PATCH_ECONF,		/*< Bad configuration option.  */
	PATCH_ENEXIST,		/*< Patch does not exist.      */
	PATCH_EEXIST,		/*< Patch already exist.       */
	PATCH_EDISASM,		/*< Disassembler error.        */
} patch_err_t;

typedef struct patch_result {
	uint64_t      cookie;
	patch_err_t   reason;
} patch_result_t;

struct patch_probe_context {
	void *user_data;	                   /*< Custom user data.          */
	patch_reg_t pc;				   /*< Program counter.           */
	patch_reg_t sp;                            /*< Stack pointer.             */
	patch_reg_t status;			   /*< Flags register.            */
	patch_reg_t gregs[PATCH_ARCH_GREGS_COUNT]; /*< General purpose registers. */
};

typedef void (*patch_probe_t)(struct patch_probe_context *ctx);

struct patch_conf {
	uint32_t flags;
	/* ^ ABI 4 ^ */
};

/**
 * patch_init() - Initialize libpatch before doing anything else.
 *
 * @abi: ABI version used by caller.  Must be inferior or equal to the one
 * supported by the library.  This is the size of `struct patch_conf`.
 *
 * @conf: Configuration to passed to initialization.
 *
 * Return: %PATCH_OK if initialization succeeded.
 */
extern patch_err_t patch_init(size_t abi, struct patch_conf *conf);
#define patch_init(CONF) patch_init(sizeof(struct patch_conf), CONF)


/**
 * patch_fini() - Finish using libpatch.
 *
 * Return: %PATCH_OK if finalization succeeded.
 */
extern patch_err_t patch_fini(void);

/**
 * patch_generic_trampoline_size() - Get generic trampoline size.
 *
 * @size: Filled with the size of generic trampoline on this architecture.
 *
 * Return:
 *
 * %PATH_OK if @size was written to.
 *
 * %PATCH_ENOTSUP if generic trampoline is not supported on the current
 * architecture.
 */
extern patch_err_t patch_generic_trampoline_size(size_t *size);

/**
 * patch_add_generic_trampoline() - Add region of memory to the pool of generic
 * trampoline.
 *
 * @at: Begining of the region of memory.
 *
 * NOTE: The region of memory added must be of greater or equal to
 * patch_generic_trampoline_size().  Also, you must assume that the region of
 * memory where the trampoline is will be made writable and executable.  This is
 * at your own security risk!
 *
 * Return:
 *
 * %PATCH_OK if operation succeeded.
 *
 * %PATCH_ENOTSUP if generic trampoline is not supported on the current
 * architecture.
 */
extern patch_err_t patch_add_generic_trampoline(uintptr_t at);

/**
 * patch_queue() - [Un]Install a tracepoint.
 *
 * @addr:              Address where to [un]install the tracepoint.  0 if @func is used.
 * @func:              Function where to [un]install the tracepoint.  %NULL if @addr is used.
 * @func_insn_offset:  Instruction offset in @func.  Ignored if @func is %NULL.
 * @what:              Operation type.
 * @probe:             Probe to be called when tracepoint is hitted.  Must be %NULL if uninstalling.
 * @user_data:         Data copied in the struct patch_probe_context passed to @probe.
 * @cookie:            Filled with an unique cookie to be used with the patch_cancel() and patch_commit().
 *
 * Return:
 *
 * %PATCH_OK: The operation has been scheduled and @cookie was written to.
 *
 * %PATCH_EINVAL: @addr is zero and @func is %NULL.
 * %PATCH_EINVAL: @addr is not on an instruction boundary.
 * %PATCH_EINVAL: @addr can not be resolved by dladdr().
 * %PATCH_EINVAL: @addr is not in a function.
 * %PATCH_EINVAL: @func can not be resolved by dlsym().
 * %PATCH_EINVAL: @func_insn_offset is bigger than instruction count of @func.
 * %PATCH_EINVAL: @op is not a valid operation.
 */
extern patch_err_t patch_queue(uintptr_t addr, const char *func, size_t func_insn_offset, patch_op_t what, patch_probe_t probe, void *user_data, uint64_t *cookie);

/**
 * patch_cancel() - Cancel a pending tracepoint operation.
 *
 * @cookie: The cookie obtains with patch_queue().
 *
 * Return:
 *
 * %PATCH_OK if the pending operation was canceled.
 *
 * %PATCH_EINVAL if not pending operation match @cookie.
 */
extern patch_err_t patch_cancel(uint64_t cookie);

/**
 * patch_commit() - Commit all pending operations.
 *
 * @results:       Pointer filled with operations that has failed.
 * @results_count: Number of operations failed in @results.
 *
 * Return:
 *
 * %PATCH_OK: If all operations were commited.  @results and @results_count are
 * not written to.
 *
 * %PATCH_EFAIL: If at least one operation has failed.  @results and
 * @results_count are written to.  *@results should be freed with free() after
 * handling of error.
 */
extern patch_err_t patch_commit(patch_result_t **results, size_t *results_count);

#endif
