#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <pthread.h>

#include <libpatch/patch.h>

#define array_size(arr) ((sizeof(arr) / sizeof(arr[0])))

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)		\
	({					\
		patch_err err = FN(ARGS);	\
		if (PATCH_OK != err) {		\
			die(#FN "(): %d", err); \
		}				\
	})

void empty_probe(struct patch_probe_context *ctx, bool ret_or_probe)
{
	(void)ctx;
	(void)ret_or_probe;
}

static inline uint64_t pow2_padding(uint64_t x, uint64_t p)
{
	return (p - (x & (p - 1u))) & (p - 1u);
}

static void usage(void)
{
	fputs("Usage: throughput-benchmark VARIANT THREADS SHM\n", stderr);
	exit(EXIT_FAILURE);
}

static size_t max_stack_depth;

static void *do_spin_increment(uint64_t *counter, size_t depth)
{
	/* Force huge stack frame to punish libpatch. */
	if (depth < max_stack_depth) {
		do_spin_increment(counter, depth + 1);
	}

	while (1) {
		*counter += 1;
		asm volatile ("":::"memory");
	}

	return NULL;
}


static void *spin_increment(void *raw_counter)
{
	uint64_t *counter = raw_counter;
	char *stack_depth;

	stack_depth = getenv("BENCHMARK_STACK_DEPTH");

	assert(stack_depth);

	max_stack_depth = atoll(stack_depth);

	return do_spin_increment(raw_counter, 0);
}

static void do_base(size_t n_threads, void *counters, size_t counter_gap)
{
	pthread_t threads[n_threads];

	assert(counters);

	for (size_t k=0; k<n_threads; ++k) {
		pthread_create(&threads[k],
			       NULL,
			       spin_increment,
			       counters + counter_gap * k);
	}
}

#ifdef WITH_LIBPATCH

#define CLOCK    CLOCK_MONOTONIC
#define MAX_NSEC 1000000000UL

void sleep_for(time_t sec, long nsec)
{
	struct timespec spec;
	int err;

	assert(0 <= sec);
	assert(0 <= nsec && nsec < MAX_NSEC);

	assert(clock_gettime(CLOCK, &spec) >= 0);

	spec.tv_sec  += sec;
	spec.tv_nsec += nsec;

	if (spec.tv_nsec >= MAX_NSEC) {
		spec.tv_sec  += spec.tv_nsec / MAX_NSEC;
		spec.tv_nsec %= MAX_NSEC;
	}

	while (0 != (err = clock_nanosleep(CLOCK, TIMER_ABSTIME, &spec, NULL))) {
		assert(EINTR == err);
	}
}

static void *spam_libpatch(void *nil)
{
	(void)nil;

	patch_op op = {
		.type  = PATCH_OP_INSTALL,
		.probe = empty_probe,
	};

	char **symbols;
	size_t symbols_cnt;
	size_t symbols_len;
	patch_result *results;
	size_t results_cnt;
	size_t max_functions;
	char *spam_count;
	int oldstate;
	time_t delay_s;
	uint64_t delay_ns;
	char *delay;

	symbols_cnt = 0;
	symbols_len = 16;

	symbols = calloc(symbols_len, sizeof(char*));

	spam_count = getenv("BENCHMARK_SPAM_COUNT");
	delay      = getenv("BENCHMARK_SPAM_DELAY");

	assert(spam_count);
	assert(delay);

	max_functions = atoll(spam_count);
	delay_ns      = atoll(delay);

	delay_s  = delay_ns / MAX_NSEC;
	delay_ns = delay_ns % MAX_NSEC;

	for (size_t i=0; i<max_functions; ++i) {

		char *func = malloc(32);

		if (symbols_cnt == symbols_len) {
			symbols_len *= 2;
			symbols = realloc(symbols, symbols_len * sizeof(char*));
		}

		snprintf(func, 32, "dummy_%d", i);

		symbols[symbols_cnt++] = func;
	}

	ensure_patch(patch_init, NULL, 0);

	while (1) {

		patch_result *results;
		size_t results_cnt;

		for (size_t i=0; i<symbols_cnt; ++i) {
			op.addr.func_sym    = symbols[i];
			op.addr.insn_offset = 0;
			ensure_patch(patch_queue, 0, &op);
		}

		patch_commit(&results, &results_cnt);
		patch_drop_results(results, results_cnt);
		patch_uninstall_all();
		patch_gc(PATCH_GC_ALL, PATCH_GC_PFLOW_SYNC);

		sleep_for(delay_s, delay_ns);
	}

	return NULL;
}
static void do_libpatch(size_t n_threads, void *counters, size_t counter_gap)
{
	pthread_t patch_thread;

	pthread_create(&patch_thread, NULL, spam_libpatch, NULL);

	do_base(n_threads, counters, counter_gap);
}
#endif

static int do_main(char *variant, char *threads, char *shm)
{
	struct variant {
		const char *name;
		void (*fn)(size_t, void *, size_t);
	};

	struct variant variants[] = {
		{ "base", do_base },
#ifdef WITH_LIBPATCH
		{ "libpatch", do_libpatch },
#endif
	};

	for (size_t i=0; i<array_size(variants); ++i) {
		if (0 == strcmp(variants[i].name, variant)) {

			int fd;
			long cache_l1_size, page_size, total_size;
			size_t n_threads;

			n_threads     = atoll(threads);
			fd            = shm_open(shm, O_RDWR, 0);
			cache_l1_size = sysconf(_SC_LEVEL1_DCACHE_LINESIZE);
			page_size     = sysconf(_SC_PAGESIZE);
			total_size    = n_threads * cache_l1_size;

			total_size += pow2_padding(total_size, page_size);

			if (fd < 0) {
				die("Could not open shared memory %s", shm);
			}

			variants[i].fn(n_threads,
				       mmap(NULL,
					    total_size,
					    PROT_READ | PROT_WRITE,
					    MAP_SHARED,
					    fd,
					    0),
				       cache_l1_size);

			pause();

			return EXIT_SUCCESS;
		}
	}

	fprintf(stderr, "No variant %s\n", variant);
	return EXIT_FAILURE;
}

int main(int argc, char *argv[])
{
	if (argc < 4) {
		usage();
	}

	return do_main(argv[1], argv[2], argv[3]);
}

#include "dummy.h"
