/* SPDX-License-Identifier: MIT */
#include <libpatch/patch.h>
#include <stdio.h>
#include <stdlib.h>

/* The two three-byte stores have just one reachable gap, exactly ten bytes. */
__asm__(".pushsection .text\n"
	".fill 160,1,0xcc\n"
	".global store_a,store_b\n"
	".type store_a,@function\n"
	"store_a: mov %rsi,(%rdi)\n ret\n"
	".size store_a,.-store_a\n"
	".fill 10,1,0x90\n"
	".type store_b,@function\n"
	"store_b: mov %rsi,(%rdi)\n ret\n"
	".size store_b,.-store_b\n"
	".fill 160,1,0xcc\n.popsection");

typedef void (*store_fn)(long *, long);
extern void store_a(long *, long);
extern void store_b(long *, long);

static const store_fn stores[] = { store_a, store_b };
static unsigned int hits[2];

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
	(void)post;
	++*(unsigned int *)ctx->user_data;
}

static patch_t install(unsigned int index, const patch_attr *attr)
{
	struct patch_location location = {
		.type = PATCH_LOCATION_ADDRESS,
		.address = (uintptr_t)stores[index],
	};
	struct patch_exec_model model = {
		.type = PATCH_EXEC_MODEL_PROBE,
		.probe.procedure = probe,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.user_data = &hits[index],
	};
	patch_t patch;
	CHECK(PATCH_OK == patch_make(&location, &model, attr, &patch, NULL));
	return patch;
}

static void exercise(unsigned int active_a, unsigned int active_b)
{
	long out = 0;
	hits[0] = hits[1] = 0;
	store_a(&out, 21);
	CHECK(out == 21);
	store_b(&out, 42);
	CHECK(out == 42);
	CHECK(hits[0] == active_a && hits[1] == active_b);
}

static void drop_and_collect(patch_t patch)
{
	CHECK(PATCH_OK == patch_drop(patch));
	CHECK(PATCH_OK == patch_commit());
	CHECK(PATCH_OK == patch_gc(PATCH_GC_PATCH, PATCH_GC_PATCH_SYNC));
}

int main(void)
{
	patch_attr attr;
	CHECK(PATCH_OK == patch_init(NULL, 0));
	CHECK(PATCH_OK == patch_attr_init(&attr, sizeof(attr)));
	CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, PATCH_TRAP_POLICY_FORBID));
	CHECK(PATCH_OK == patch_attr_set_initial_state(&attr, PATCH_ENABLED));

	for (unsigned int first = 0; first < 2; ++first) {
		patch_t a = install(first, &attr);
		patch_t b = install(1 - first, &attr);
		CHECK(PATCH_OK == patch_commit());
		exercise(1, 1);
		drop_and_collect(a);
		exercise(first, 1 - first);
		a = install(first, &attr);
		CHECK(PATCH_OK == patch_commit());
		exercise(1, 1);
		drop_and_collect(b);
		exercise(1 - first, first);
		drop_and_collect(a);
		exercise(0, 0);
	}
	CHECK(PATCH_OK == patch_attr_fini(&attr));
	CHECK(PATCH_OK == patch_fini());
	return 0;
}
