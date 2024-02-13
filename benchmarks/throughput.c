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

#include <dlfcn.h>
#include <pthread.h>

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

void empty_probe(struct patch_exec_context *ctx, u8 ret_or_probe)
{
	(void) ctx;
	(void) ret_or_probe;
}

static void usage(void)
{
	fputs("Usage: throughput-benchmark VARIANT THREADS SHM\n", stderr);
	exit(EXIT_FAILURE);
}

static size_t max_stack_depth;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Winfinite-recursion"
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
#pragma GCC diagnostic pop

static void *spin_increment(void *raw_counter)
{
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

#define CLOCK	 CLOCK_MONOTONIC
#define MAX_NSEC 1000000000L

void sleep_for(time_t sec, long nsec)
{
	struct timespec spec;
	int err;

	assert(0 <= sec);
	assert(0 <= nsec && nsec < MAX_NSEC);

	(void) clock_gettime(CLOCK, &spec);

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

static uptr find_dummy(size_t k)
{
	char func[80];
	void *dummy;

	snprintf(func, sizeof(func), "dummy_%zu", k);

	dummy = dlsym(RTLD_DEFAULT, func);

	assert(dummy);

	return cast(uptr, dummy);
}

static void *spam_libpatch(void *barrier)
{
	size_t max_functions;
	char *spam_count;
	time_t delay_s;
	uint64_t delay_ns;
	char *delay;

	spam_count = getenv("BENCHMARK_SPAM_COUNT");
	delay	   = getenv("BENCHMARK_SPAM_DELAY");

	assert(spam_count);
	assert(delay);

	max_functions = atoll(spam_count);
	delay_ns      = atoll(delay);

	delay_s	 = delay_ns / MAX_NSEC;
	delay_ns = delay_ns % MAX_NSEC;

	ensure_patch(patch_init, NULL, 0);

	for (size_t i=0; i<max_functions; ++i) {

		struct patch_location location = {
			.type        = PATCH_LOCATION_RANGE,
			.direction   = PATCH_LOCATION_FORWARD,
			.algorithm   = PATCH_LOCATION_FIRST,
			.range.lower = find_dummy(i),
			.range.upper = 0,
		};

		struct patch_exec_model exec_model = {
			.type                    = PATCH_EXEC_MODEL_PROBE,
			.probe.read_registers    = 0,
			.probe.write_registers   = 0,
			.probe.clobber_registers = PATCH_REGS_ALL,
			.probe.procedure         = &empty_probe,
		};

		patch_t patch;

		ensure_patch(patch_make,
			     &location,
			     &exec_model,
			     PATCH_ABI_OS,
			     PATCH_DISABLED,
			     0,
			     &patch,
			     NULL);
	}

	pthread_barrier_wait(barrier);
	while (1) {

		(void) patch_enable_all();
		(void) patch_commit();
		(void) patch_disable_all();
		(void) patch_commit();
		(void) patch_gc(PATCH_GC_PATCH, 0);

		sleep_for(delay_s, delay_ns);
	}

	return NULL;
}
static void do_libpatch(size_t n_threads, void *counters, size_t counter_gap)
{
	pthread_t patch_thread;
	pthread_barrier_t barrier;

	pthread_barrier_init(&barrier, NULL, 2);

	pthread_create(&patch_thread, NULL, spam_libpatch, &barrier);
	pthread_barrier_wait(&barrier);

	do_base(n_threads, counters, counter_gap);
}

static int do_main(char *variant, char *threads, char *shm)
{
	struct variant {
		const char *name;
		void (*fn)(size_t, void *, size_t);
	};

	struct variant variants[] = {
		{ "base", do_base },
		{ "libpatch", do_libpatch },
	};

	for (size_t i=0; i<array_size(variants); ++i) {
		if (0 == strcmp(variants[i].name, variant)) {

			int fd;
			long cache_l1_size, page_size, total_size;
			size_t n_threads;

			n_threads     = atoll(threads);
			fd	      = shm_open(shm, O_RDWR, 0);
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
