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

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

struct patch_probe_context;

void empty_probe(struct patch_probe_context *ctx, bool ret_or_probe)
{
	(void)ctx;
	(void)ret_or_probe;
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

static int do_main(char *threads, char *shm)
{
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

	do_base(n_threads,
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

int main(int argc, char *argv[])
{
	if (argc < 3) {
		fprintf(stderr, "Usage: %s THREADS SHM\n", argv[0]);
		exit(EXIT_FAILURE);
	}

	return do_main(argv[1], argv[2]);
}
