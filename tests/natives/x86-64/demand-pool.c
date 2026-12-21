/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <libpatch/patch.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

/* No reachable padding. An alias jump must preserve the pop and ret. */
__asm__(".pushsection .text\n"
	".fill 160,1,0xcc\n"
	".global weighted_sum,sum_site\n"
	".type weighted_sum,@function\n"
	"weighted_sum: push %rbp\n"
	"sum_site: leal 7(%rdi,%rsi,2),%eax\n"
	"pop %rbp\n ret\n"
	".size weighted_sum,.-weighted_sum\n"
	".fill 160,1,0xcc\n"
	".global conditional_sum,conditional_site\n"
	".type conditional_sum,@function\n"
	"conditional_sum: push %rbp\n"
	"xorl %eax,%eax\n testl %edi,%edi\n je 1f\n"
	"conditional_site: leal 7(%rdi),%eax\n"
	"1: nop\n pop %rbp\n ret\n"
	".size conditional_sum,.-conditional_sum\n"
	".fill 160,1,0xcc\n.popsection");

extern int weighted_sum(int, int);
extern int conditional_sum(int);
extern const volatile unsigned char conditional_site[];
extern const volatile unsigned char sum_site[];

static void check(int success, const char *expression, int line)
{
	if (!success) {
		fprintf(stderr, "demand-pool.c:%d: failed: %s\n", line, expression);
		exit(EXIT_FAILURE);
	}
}

#define CHECK(expr) check((expr), #expr, __LINE__)

/* Fail one metadata allocation, leaving the rest of the process unaffected. */
extern void *__libc_calloc(size_t, size_t);
static volatile unsigned int fail_at, remaining, attempts, failures;
static volatile unsigned int deny_maps;

int memfd_create(const char *name, unsigned int flags)
{
	if (!strcmp(name, "libpatch:demand-trampoline")) {
		++attempts;
		if (deny_maps) {
			errno = EMFILE;
			return -1;
		}
		remaining = fail_at;
	}
	return syscall(SYS_memfd_create, name, flags);
}

void *calloc(size_t count, size_t size)
{
	if (remaining && !--remaining) {
		++failures;
		fail_at = 0;
		errno = ENOMEM;
		return NULL;
	}
	return __libc_calloc(count, size);
}

static volatile unsigned int hits;

static void probe(struct patch_exec_context *ctx, uint8_t post)
{
	(void)ctx;
	(void)post;
	++hits;
}

static void exercise(unsigned int wxe)
{
	struct patch_option option = {
		.type = PATCH_OPT_ENABLE_WXE,
		.enable_wxe = wxe,
	};
	struct patch_location location = {
		.type = PATCH_LOCATION_ADDRESS,
		.address = (uintptr_t)sum_site,
	};
	struct patch_exec_model model = {
		.type = PATCH_EXEC_MODEL_PROBE,
		.probe.procedure = probe,
		.probe.clobber_registers = PATCH_REGS_ALL,
	};
	patch_attr attr;
	patch_t patch;

	CHECK(PATCH_OK == patch_init(&option, 1));
	CHECK(PATCH_OK == patch_attr_init(&attr, sizeof(attr)));
	CHECK(PATCH_OK == patch_attr_set_initial_state(&attr, PATCH_ENABLED));
	attempts = failures = hits = 0;

	/* Alias and punning share one budget, renewed for each patch. */
	CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, PATCH_TRAP_POLICY_ALLOW));
	deny_maps = 1;
	for (unsigned int i = 0; i < 2; ++i) {
		attempts = 0;
		CHECK(PATCH_ERR_FAIL == patch_make(&location, &model, &attr, &patch, NULL));
		CHECK(attempts == 16);
		CHECK(sum_site[0] == 0x8d && weighted_sum(3, 5) == 20 && hits == 0);
	}
	deny_maps = 0;
	attempts = 0;

	/* Pool and bitmap, address pair, then GC registration. */
	for (unsigned int i = 1; i <= 3; ++i) {
		enum patch_trap_policy policy = i == 3 ?
			PATCH_TRAP_POLICY_ALLOW : PATCH_TRAP_POLICY_FORBID;

		CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, policy));
		fail_at = i;
		CHECK(PATCH_ERR_FAIL == patch_make(&location, &model, &attr, &patch, NULL));
		CHECK(attempts == i && failures == i);
		CHECK(sum_site[0] == 0x8d && weighted_sum(3, 5) == 20 && hits == 0);
	}

	/* The caller can force a trap, then retry the same jump window. */
	CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, PATCH_TRAP_POLICY_FORCE));
	CHECK(PATCH_OK == patch_make(&location, &model, &attr, &patch, NULL));
	CHECK(PATCH_OK == patch_commit());
	CHECK(attempts == 3 && sum_site[0] == 0xcc);
	CHECK(weighted_sum(3, 5) == 20 && hits == 1);
	CHECK(PATCH_OK == patch_drop(patch));
	CHECK(PATCH_OK == patch_commit());

	CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, PATCH_TRAP_POLICY_FORBID));
	CHECK(PATCH_OK == patch_make(&location, &model, &attr, &patch, NULL));
	CHECK(PATCH_OK == patch_commit());
	CHECK(attempts == 4 && sum_site[0] == 0x90 && sum_site[1] == 0xe9);
	CHECK(sum_site[4] == 0x5d && sum_site[5] == 0xc3);
	CHECK(weighted_sum(3, 5) == 20 && hits == 2);
	CHECK(PATCH_OK == patch_drop(patch));
	CHECK(PATCH_OK == patch_commit());
	CHECK(sum_site[0] == 0x8d && weighted_sum(3, 5) == 20 && hits == 2);

	/*
	 * The 3-byte site reuses the pool after a carry in the page offset.
	 * A taken branch must still be able to enter the original epilogue.
	 */
	location.address = (uintptr_t)conditional_site;
	CHECK(PATCH_OK == patch_make(&location, &model, &attr, &patch, NULL));
	CHECK(PATCH_OK == patch_commit());
	CHECK(attempts == 4 && conditional_site[0] == 0x90 && conditional_site[1] == 0xe9);
	CHECK(conditional_site[3] == 0x90 && conditional_site[4] == 0x5d &&
	      conditional_site[5] == 0xc3);
	CHECK(conditional_sum(0) == 0 && hits == 2);
	CHECK(conditional_sum(3) == 10 && hits == 3);
	CHECK(PATCH_OK == patch_drop(patch));
	CHECK(PATCH_OK == patch_commit());
	CHECK(conditional_site[0] == 0x8d && conditional_sum(3) == 10 && hits == 3);
	CHECK(PATCH_OK == patch_attr_fini(&attr));
	CHECK(PATCH_OK == patch_fini());
}

int main(void)
{
	exercise(0);
	exercise(1);
	return 0;
}
