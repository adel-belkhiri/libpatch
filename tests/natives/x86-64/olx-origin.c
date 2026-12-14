/* SPDX-License-Identifier: MIT */
/*
 * patch_olx_origin(): reverse lookup of any PC in an OLX buffer.
 *
 * The probed site relocates three two-byte instructions (the 5-byte jump
 * covers them), so the OLX buffer has a probe prologue, three relocated
 * instructions and the jump back.  The trap policy is FORBID, so the patch is
 * a jump and the region is the same on every run.  The test checks every byte of it against the exact-start
 * lookup, the addresses around it, NULL output, pre-init behaviour, that the
 * thread's last error survives hits and misses, heap and mutex activity on the
 * main thread, on a new thread (first use and warmed) and on a new thread
 * registered with patch_register_thread(), and lookups racing snapshot
 * publication and retirement.
 */
#define _GNU_SOURCE
#include <libpatch/patch.h>

#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

__asm__(".pushsection .text\n"
	".fill 160,1,0xcc\n"
	".global site_a\n"
	".type site_a,@function\n"
	"site_a:\n"
	"	mov %esi,(%rdi)\n"	/* 89 37 */
	"	inc %eax\n"		/* ff c0 */
	"	inc %edx\n"		/* ff c2 */
	"	add %esi,%eax\n"
	"	ret\n"
	".size site_a,.-site_a\n"
	".fill 160,1,0xcc\n"
	".global site_b\n"
	".type site_b,@function\n"
	"site_b:\n"
	"	mov %esi,(%rdi)\n"
	"	inc %eax\n"
	"	inc %edx\n"
	"	add %esi,%eax\n"
	"	ret\n"
	".size site_b,.-site_b\n"
	".fill 160,1,0xcc\n"
	".popsection");

extern void site_a(int *, int);
extern void site_b(int *, int);

#define REGION_BYTES 6u
#define REGION_INSNS 3u

static const uintptr_t region_offsets[REGION_INSNS] = { 0, 2, 4 };

static void check(int success, const char *expression, int line)
{
	if (!success) {
		fprintf(stderr, "olx-origin.c:%d: failed: %s\n", line, expression);
		exit(EXIT_FAILURE);
	}
}

#define CHECK(expr) check((expr), #expr, __LINE__)

/* Heap and mutex calls made by the measuring thread. */
extern void *__libc_malloc(size_t);
extern void *__libc_calloc(size_t, size_t);
extern void *__libc_realloc(void *, size_t);
extern void __libc_free(void *);

static __thread volatile int measuring;
static __thread volatile unsigned int heap_calls, mutex_locks;
static int (*real_mutex_lock)(pthread_mutex_t *);

void *malloc(size_t n)
{
	heap_calls += measuring;
	return __libc_malloc(n);
}

void *calloc(size_t n, size_t s)
{
	heap_calls += measuring;
	return __libc_calloc(n, s);
}

void *realloc(void *p, size_t n)
{
	heap_calls += measuring;
	return __libc_realloc(p, n);
}

void free(void *p)
{
	heap_calls += measuring;
	__libc_free(p);
}

/* Resolved on first use: liburcu-bp's constructor locks before ours runs. */
int pthread_mutex_lock(pthread_mutex_t *mutex)
{
	int (*lock)(pthread_mutex_t *) =
		__atomic_load_n(&real_mutex_lock, __ATOMIC_RELAXED);

	if (!lock) {
		lock = (int (*)(pthread_mutex_t *))
			dlsym(RTLD_NEXT, "pthread_mutex_lock");
		if (!lock) {
			abort();
		}
		__atomic_store_n(&real_mutex_lock, lock, __ATOMIC_RELAXED);
	}
	mutex_locks += measuring;
	return lock(mutex);
}

static void probe(struct patch_exec_context *ctx, uint8_t post)
{
	(void)post;
	__atomic_add_fetch((unsigned int *)ctx->user_data, 1, __ATOMIC_RELAXED);
}

static unsigned int probe_hits;

static patch_t install(void (*site)(int *, int))
{
	struct patch_location location = {
		.type = PATCH_LOCATION_ADDRESS,
		.address = (uintptr_t)site,
	};
	struct patch_exec_model model = {
		.type = PATCH_EXEC_MODEL_PROBE,
		.probe.procedure = probe,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.user_data = &probe_hits,
	};
	struct patch_location_results results = { 0 };
	patch_attr attr;
	patch_t patch;

	CHECK(PATCH_OK == patch_attr_init(&attr, sizeof(attr)));
	CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, PATCH_TRAP_POLICY_FORBID));
	CHECK(PATCH_OK == patch_attr_set_initial_state(&attr, PATCH_ENABLED));
	if (PATCH_OK != patch_make(&location, &model, &attr, &patch, &results)) {
		for (size_t i = 0; i < results.count; ++i) {
			for (struct patch_error *e = results.results[i].error; e; e = e->next) {
				fprintf(stderr, "patch_make: %s %s\n", e->message,
					e->irritant ? e->irritant : "");
			}
		}
		CHECK(!"patch_make");
	}
	CHECK(PATCH_OK == patch_attr_fini(&attr));
	CHECK(PATCH_OK == patch_commit());

	return patch;
}

static void retire(patch_t patch)
{
	CHECK(PATCH_OK == patch_drop(patch));
	CHECK(PATCH_OK == patch_commit());
	CHECK(PATCH_OK == patch_gc(PATCH_GC_ALL, PATCH_GC_PATCH_SYNC));
}

static uintptr_t olx_base;
static size_t olx_len;
static uintptr_t expected[4096];	/* exact-start reference, per OLX byte */

/* Build the per-byte reference from patch_olx_original_pc() exact starts. */
static void build_reference(uintptr_t site)
{
	uintptr_t last = site;
	unsigned int starts = 0;

	CHECK(olx_len > REGION_BYTES && olx_len <= sizeof(expected) / sizeof(expected[0]));

	for (size_t i = 0; i < olx_len; ++i) {
		uintptr_t pc;

		if (PATCH_OK == patch_olx_original_pc(olx_base + i, &pc)) {
			CHECK(starts < REGION_INSNS);
			CHECK(pc == site + region_offsets[starts]);
			CHECK(pc >= last);
			last = pc;
			++starts;
		}
		expected[i] = last;
	}
	CHECK(starts == REGION_INSNS);
	printf("OLX %#lx+%zu: %u relocated instructions\n",
	       (unsigned long)olx_base, olx_len, starts);
}

/* Every byte, the bytes around the buffer, NULL output. */
static void exercise(const char *name, uintptr_t site, int must_be_lock_free)
{
	uintptr_t pc = 1234;
	unsigned int transitions = 0;

	heap_calls = 0;
	mutex_locks = 0;
	measuring = 1;

	CHECK(PATCH_NOP == patch_olx_origin(0x10000, &pc) && pc == 1234);
	CHECK(PATCH_NOP == patch_olx_origin(olx_base, NULL));
	CHECK(PATCH_NOP == patch_olx_origin(olx_base - 1, &pc) && pc == 1234);
	CHECK(PATCH_NOP == patch_olx_origin(olx_base + olx_len, &pc) && pc == 1234);
	CHECK(PATCH_NOP == patch_olx_origin(site, &pc) && pc == 1234);

	for (size_t i = 0; i < olx_len; ++i) {
		uintptr_t previous = pc;

		CHECK(PATCH_OK == patch_olx_origin(olx_base + i, &pc));
		CHECK(pc == expected[i]);
		transitions += (i > 0 && pc != previous);
	}

	measuring = 0;

	CHECK(PATCH_OK == patch_olx_origin(olx_base, &pc) && pc == site);
	CHECK(PATCH_OK == patch_olx_origin(olx_base + olx_len - 1, &pc) &&
	      pc == site + region_offsets[REGION_INSNS - 1]);
	CHECK(transitions == REGION_INSNS - 1);

	printf("%-22s heap calls=%u mutex locks=%u\n", name, heap_calls, mutex_locks);
	CHECK(0 == heap_calls);
	if (must_be_lock_free) {
		CHECK(0 == mutex_locks);
	}
}

static void *unregistered_thread(void *arg)
{
	exercise("new thread, first use", (uintptr_t)arg, 0);
	exercise("new thread, warmed", (uintptr_t)arg, 1);
	return NULL;
}

static void *registered_thread(void *arg)
{
	CHECK(PATCH_OK == patch_register_thread());
	CHECK(PATCH_OK == patch_register_thread());
	exercise("new thread, registered", (uintptr_t)arg, 1);
	return NULL;
}

static void run_thread(void *(*fn)(void *), uintptr_t site)
{
	pthread_t thread;

	CHECK(0 == pthread_create(&thread, NULL, fn, (void *)site));
	CHECK(0 == pthread_join(thread, NULL));
}

/* Lookups racing publication and retirement. */
#define RACE_ROUNDS 200

static uintptr_t window_base, window_len;	/* last published buffer */
static int race_done;
static unsigned long race_hits, race_misses;

static int in_region(uintptr_t pc, uintptr_t site)
{
	for (unsigned int k = 0; k < REGION_INSNS; ++k) {
		if (pc == site + region_offsets[k]) {
			return 1;
		}
	}
	return 0;
}

static void *race_reader(void *arg)
{
	(void)arg;

	CHECK(PATCH_OK == patch_register_thread());

	while (!__atomic_load_n(&race_done, __ATOMIC_ACQUIRE)) {
		uintptr_t base = __atomic_load_n(&window_base, __ATOMIC_ACQUIRE);
		uintptr_t len = __atomic_load_n(&window_len, __ATOMIC_ACQUIRE);

		for (uintptr_t i = 0; base && i < len; ++i) {
			uintptr_t pc = 0;
			patch_status status = patch_olx_origin(base + i, &pc);

			if (PATCH_OK == status) {
				CHECK(in_region(pc, (uintptr_t)site_a) ||
				      in_region(pc, (uintptr_t)site_b));
				++race_hits;
			} else {
				CHECK(PATCH_NOP == status && 0 == pc);
				++race_misses;
			}
		}
	}

	return NULL;
}

static void race(void)
{
	pthread_t reader;

	CHECK(0 == pthread_create(&reader, NULL, race_reader, NULL));

	for (unsigned int round = 0; round < RACE_ROUNDS; ++round) {
		void (*site)(int *, int) = (round & 1) ? site_b : site_a;
		unsigned int hits_before = probe_hits;
		uintptr_t base, pc;
		size_t len;
		patch_t patch;
		int out = 0;

		patch = install(site);
		CHECK(PATCH_OK == patch_olx(patch, &base, &len));
		__atomic_store_n(&window_len, 0, __ATOMIC_RELEASE);
		__atomic_store_n(&window_base, base, __ATOMIC_RELEASE);
		__atomic_store_n(&window_len, len, __ATOMIC_RELEASE);

		site(&out, (int)round);
		CHECK(out == (int)round && probe_hits == hits_before + 1);
		CHECK(PATCH_OK == patch_olx_origin(base, &pc) && pc == (uintptr_t)site);
		CHECK(PATCH_OK == patch_olx_origin(base + len - 1, &pc) &&
		      in_region(pc, (uintptr_t)site));

		retire(patch);

		/* Unlinked: no snapshot covers the retired buffer any more. */
		pc = 0;
		CHECK(PATCH_NOP == patch_olx_origin(base, &pc) && 0 == pc);
		CHECK(PATCH_NOP == patch_olx_origin(base + len - 1, &pc) && 0 == pc);
	}

	__atomic_store_n(&race_done, 1, __ATOMIC_RELEASE);
	CHECK(0 == pthread_join(reader, NULL));
	printf("race: %u rounds, reader hits=%lu misses=%lu\n",
	       RACE_ROUNDS, race_hits, race_misses);
}

int main(void)
{
	uintptr_t pc = 123;
	struct patch_error before, after;
	patch_t patch;
	int out = 0;

	alarm(120);

	/* Before patch_init(). */
	CHECK(PATCH_NOP == patch_olx_origin((uintptr_t)site_a, &pc) && pc == 123);
	CHECK(PATCH_NOP == patch_olx_origin(0x10000, NULL));
	CHECK(PATCH_OK == patch_register_thread());

	CHECK(PATCH_OK == patch_init(NULL, 0));

	/* Nothing published yet. */
	CHECK(PATCH_NOP == patch_olx_origin((uintptr_t)site_a, &pc) && pc == 123);

	patch = install(site_a);
	CHECK(PATCH_OK == patch_olx(patch, &olx_base, &olx_len));
	site_a(&out, 7);
	CHECK(out == 7 && probe_hits == 1);
	build_reference((uintptr_t)site_a);

	/* A pre-existing error survives hits, misses and registration. */
	CHECK(PATCH_ERR_LOCATION == patch_olx_original_pc(0x10000, &pc));
	CHECK(PATCH_ERR_LOCATION == patch_last_error(&before));
	exercise("main thread", (uintptr_t)site_a, 1);
	CHECK(PATCH_OK == patch_register_thread());
	CHECK(PATCH_ERR_LOCATION == patch_last_error(&after));
	CHECK(before.message == after.message && before.irritant == after.irritant);

	run_thread(unregistered_thread, (uintptr_t)site_a);
	run_thread(registered_thread, (uintptr_t)site_a);

	retire(patch);
	pc = 0;
	CHECK(PATCH_NOP == patch_olx_origin(olx_base, &pc) && 0 == pc);

	race();

	CHECK(PATCH_OK == patch_fini());
	CHECK(PATCH_NOP == patch_olx_origin(olx_base, &pc) && 0 == pc);

	puts("olx-origin: ok");
	return 0;
}
