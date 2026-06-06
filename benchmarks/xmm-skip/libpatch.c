/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * xmm-skip microbenchmark.
 *
 * Measures the per-invocation cost of the generic handler's xmm0-7 save/restore
 * on the AROUND-on-indirect-call path, which exercises *both* handlers:
 *
 *   - the pre probe through generic_handler  (xmm gate added in 6cc3a90), and
 *   - the post probe through dynamic_handler (xmm gate added alongside this
 *     benchmark).
 *
 * The same hot `call *%rax' site is instrumented with an empty AROUND probe
 * under two register declarations:
 *
 *   PATCH_REGS_GP_XMM   - declares the SSE registers, so both handlers save and
 *                         restore xmm0-7 (16 movdqu per invocation).
 *   PATCH_REGS_GP_ONLY  - SSE-free, so both handlers set TRAMPOLINE_SKIP_XMM and
 *                         skip the save/restore.
 *
 * The probe body is identical in both cases, so the difference in ns/call is the
 * xmm save/restore cost the skip removes.
 *
 * Usage: for-libpatch [ITERS] [ROUNDS]
 */

#define _GNU_SOURCE

#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <libpatch/patch.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (PATCH_OK != status) {		\
			die(#FN "(): %d", status);	\
		}					\
	})

/* SSE-free call target reached through the instrumented indirect call. */
__attribute__((noinline, used))
static void callee(void)
{
	asm volatile ("" ::: "memory");
}

/*
 * The single patchable indirect-call site.  noinline so the global label is
 * emitted exactly once.  The call is encoded as a 5-byte `call *%rax' (three
 * redundant REX prefixes + ff d0) so it can be replaced by a 5-byte jump, the
 * same trick used by the around-indirect-register-call test.
 */
extern char bench_call_site[];

__attribute__((noinline, used))
static void hot(void)
{
	asm volatile (
		"lea callee(%%rip), %%rax\n\t"
		".globl bench_call_site\n\t"
		"bench_call_site:\n\t"
		".byte 0x40, 0x40, 0x40, 0xff, 0xd0\n\t" /* call *%rax */
		:
		:
		: "rax", "rcx", "rdx", "rsi", "rdi",
		  "r8", "r9", "r10", "r11", "cc", "memory");
}

#define NSEC_PER_SEC 1000000000ULL

static unsigned long long now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long long)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

/* Minimum ns/call over ROUNDS timed loops of ITERS iterations each. */
static double measure(size_t iters, size_t rounds)
{
	double best = 1e30;

	/* Warm up I-cache, branch predictors and the OLX path. */
	for (size_t i = 0; i < iters / 8 + 1; ++i) {
		hot();
	}

	for (size_t r = 0; r < rounds; ++r) {
		unsigned long long t0 = now_ns();
		for (size_t i = 0; i < iters; ++i) {
			hot();
		}
		unsigned long long t1 = now_ns();

		double ns = (double)(t1 - t0) / (double)iters;
		if (ns < best) {
			best = ns;
		}
	}

	return best;
}

static void probe(struct patch_exec_context *ctx, u8 ret)
{
	(void) ctx;
	(void) ret;
}

static patch_t install(patch_reg clobber)
{
	struct patch_location location = {
		.type      = PATCH_LOCATION_ADDRESS,
		.algorithm = PATCH_LOCATION_FIRST,
		.address   = cast(uptr, bench_call_site),
	};

	struct patch_exec_model exec_model = {
		.type                    = PATCH_EXEC_MODEL_PROBE_AROUND,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = clobber,
		.probe.procedure         = &probe,
		.probe.user_data         = NULL,
	};

	patch_t patch;

	ensure_patch(patch_make, &location, &exec_model, NULL, &patch, NULL);
	ensure_patch(patch_enable, patch);
	ensure_patch(patch_commit);

	return patch;
}

static void uninstall(patch_t patch)
{
	ensure_patch(patch_drop, patch);
	ensure_patch(patch_commit);
}

int main(int argc, char *argv[])
{
	size_t iters  = argc > 1 ? strtoull(argv[1], NULL, 0) : 20000000;
	size_t rounds = argc > 2 ? strtoull(argv[2], NULL, 0) : 5;

	double base, with_xmm, skip_xmm;
	patch_t patch;

	/* Pin to the current CPU to cut scheduling jitter, best effort. */
	{
		cpu_set_t set;
		CPU_ZERO(&set);
		CPU_SET(sched_getcpu(), &set);
		(void) sched_setaffinity(0, sizeof(set), &set);
	}

	ensure_patch(patch_init, NULL, 0);

	base = measure(iters, rounds);

	patch = install(PATCH_REGS_GP_XMM);
	with_xmm = measure(iters, rounds);
	uninstall(patch);

	patch = install(PATCH_REGS_GP_ONLY);
	skip_xmm = measure(iters, rounds);
	uninstall(patch);

	printf("iters=%zu rounds=%zu (min ns/call)\n", iters, rounds);
	printf("  uninstrumented        : %7.3f ns/call\n", base);
	printf("  AROUND, GP_XMM (save) : %7.3f ns/call\n", with_xmm);
	printf("  AROUND, GP_ONLY (skip): %7.3f ns/call\n", skip_xmm);
	printf("  xmm save/restore cost : %7.3f ns/call  (%.1f%% of instrumented overhead)\n",
	       with_xmm - skip_xmm,
	       100.0 * (with_xmm - skip_xmm) / (with_xmm - base));

	return EXIT_SUCCESS;
}
