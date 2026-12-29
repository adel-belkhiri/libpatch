/* SPDX-License-Identifier: MIT */
#include <libpatch/patch.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * check_* falls through its padding into raw_*, like glibc's __memcpy_chk into
 * memmove.  This padding is the only gap in reach of the three-byte store at
 * probe_*, which has no room for a five-byte jump.  The instruction before the
 * store must not be skipped.  OFFSET is where check_* starts in a quadword; its
 * padding starts five bytes later.  The unwind information covers the padding
 * for patch_gc().
 */
#define LAYOUT(NAME, OFFSET, PADDING)					\
	__asm__(".pushsection .text\n"					\
		".fill 160,1,0xcc\n"					\
		".balign 8,0xcc\n"					\
		".fill " #OFFSET ",1,0xc3\n"				\
		".global check_" #NAME ",raw_" #NAME ",probe_" #NAME "\n" \
		".type check_" #NAME ",@function\n"			\
		"1: ret\n"						\
		".cfi_startproc\n"					\
		"check_" #NAME ": test %rdi,%rdi\n je 1b\n"		\
		".size check_" #NAME ",.-check_" #NAME "\n"		\
		".byte " PADDING "\n"					\
		".type raw_" #NAME ",@function\n"			\
		"raw_" #NAME ": lea 1(%rsi),%rsi\n"			\
		"probe_" #NAME ": mov %rsi,(%rdi)\n ret\n"		\
		".cfi_endproc\n"					\
		".size raw_" #NAME ",.-raw_" #NAME "\n"			\
		".fill 160,1,0xcc\n.popsection");			\
	extern void check_##NAME(long *, long);				\
	extern void raw_##NAME(long *, long);				\
	extern const char probe_##NAME[]

#define NOP2  "0x66,0x90"
#define NOP11 "0x66,0x66,0x2e,0x0f,0x1f,0x84,0x00,0x00,0x00,0x00,0x00"

/* The padding of glibc's __memcpy_chk. */
LAYOUT(large, 7, NOP11 "," NOP11 "," NOP11 "," NOP2);
/* No NOP has room for a jump over a jump. */
LAYOUT(small, 7, "0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90");
/* The jump over the jump could not be stored at once. */
LAYOUT(split, 1, NOP11);

typedef void (*store_fn)(long *, long);

struct layout {
	store_fn check;
	store_fn raw;
	const char *probed;
	int      usable;
};

static const struct layout layouts[] = {
	{ check_large, raw_large, probe_large, 1 },
	{ check_small, raw_small, probe_small, 0 },
	{ check_split, raw_split, probe_split, 0 },
};

static unsigned int hits;
static int stop;

static void check(int success, const char *expression)
{
	if (!success) {
		fprintf(stderr, "failed: %s\n", expression);
		exit(EXIT_FAILURE);
	}
}

#define CHECK(expr) check((expr), #expr)

static void probe(struct patch_exec_context *ctx, uint8_t post)
{
	(void)ctx;
	(void)post;
	__atomic_add_fetch(&hits, 1, __ATOMIC_RELAXED);
}

static patch_status install(const struct layout *layout,
			    enum patch_trap_policy policy, patch_t *patch)
{
	struct patch_location location = {
		.type = PATCH_LOCATION_ADDRESS,
		.address = (uintptr_t)layout->probed,
	};
	struct patch_exec_model model = {
		.type = PATCH_EXEC_MODEL_PROBE,
		.probe.procedure = probe,
		.probe.clobber_registers = PATCH_REGS_ALL,
	};
	patch_attr attr;
	patch_status ret;

	CHECK(PATCH_OK == patch_attr_init(&attr, sizeof(attr)));
	CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, policy));
	CHECK(PATCH_OK == patch_attr_set_initial_state(&attr, PATCH_ENABLED));
	ret = patch_make(&location, &model, &attr, patch, NULL);
	CHECK(PATCH_OK == patch_attr_fini(&attr));
	CHECK(PATCH_OK == patch_commit());
	return ret;
}

static void drop_and_collect(patch_t patch)
{
	patch_status ret;

	CHECK(PATCH_OK == patch_drop(patch));
	CHECK(PATCH_OK == patch_commit());
	/* It can fail to unwind a thread that is in a probe. */
	do {
		ret = patch_gc(PATCH_GC_PATCH, PATCH_GC_PATCH_SYNC);
	} while (PATCH_ERR_GC == ret);
	CHECK(PATCH_OK == ret);
}

static void exercise(const struct layout *layout, unsigned int expected_hits)
{
	long out = 0;

	hits = 0;
	layout->raw(&out, 21);
	CHECK(out == 22);
	layout->check(&out, 42);
	CHECK(out == 43);
	layout->check(NULL, 0);
	CHECK(hits == expected_hits);
}

static void test_layout(const struct layout *layout)
{
	char original[64];
	const char *code = (const char *)layout->check;
	size_t size = layout->probed + 4 - code;
	patch_t patch;

	CHECK(size <= sizeof(original));
	memcpy(original, code, size);

	for (int round=0; round<3; ++round) {
		int installed = PATCH_OK == install(layout, PATCH_TRAP_POLICY_FORBID, &patch);

		CHECK(installed == layout->usable);
		exercise(layout, installed ? 2 : 0);
		if (installed) {
			drop_and_collect(patch);
		}
		exercise(layout, 0);
		CHECK(0 == memcmp(original, code, size));
	}

	CHECK(PATCH_OK == install(layout, PATCH_TRAP_POLICY_FORCE, &patch));
	exercise(layout, 2);
	drop_and_collect(patch);
	exercise(layout, 0);
	CHECK(0 == memcmp(original, code, size));
}

static void *run_padding(void *arg)
{
	const struct layout *layout = arg;
	long out, value = 1;

	while (!__atomic_load_n(&stop, __ATOMIC_RELAXED)) {
		out = 0;
		layout->check(&out, value);
		CHECK(out == value + 1);
		++value;
	}

	return NULL;
}

/* Install and remove the jumps while other threads run through the padding. */
static void test_threads(const struct layout *layout)
{
	pthread_t threads[3];
	patch_t patch;

	__atomic_store_n(&stop, 0, __ATOMIC_RELAXED);
	for (size_t i=0; i<3; ++i) {
		CHECK(0 == pthread_create(&threads[i], NULL, run_padding, (void *)layout));
	}

	for (int round=0; round<100; ++round) {
		CHECK(PATCH_OK == install(layout, PATCH_TRAP_POLICY_FORBID, &patch));
		__atomic_store_n(&hits, 0, __ATOMIC_RELAXED);
		while (!__atomic_load_n(&hits, __ATOMIC_RELAXED)) {
		}
		drop_and_collect(patch);
	}

	__atomic_store_n(&stop, 1, __ATOMIC_RELAXED);
	for (size_t i=0; i<3; ++i) {
		CHECK(0 == pthread_join(threads[i], NULL));
	}
}

static void test_all(unsigned int wxe)
{
	struct patch_option option = {
		.type = PATCH_OPT_ENABLE_WXE,
		.enable_wxe = wxe,
	};

	CHECK(PATCH_OK == patch_init(&option, 1));

	for (size_t i=0; i<sizeof(layouts)/sizeof(layouts[0]); ++i) {
		test_layout(&layouts[i]);
	}
	test_threads(&layouts[0]);

	CHECK(PATCH_OK == patch_fini());
}

int main(void)
{
	test_all(0);
	test_all(1);
	return 0;
}
