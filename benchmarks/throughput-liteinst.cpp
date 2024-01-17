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
#include <vector>

#include <dlfcn.h>
#include <pthread.h>

#include <liteinst.hpp>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define array_size(arr) (sizeof(arr) / sizeof(arr[0]))

static inline uint64_t pow2_padding(uint64_t x, uint64_t p)
{
	return (p - (x & (p - 1u))) & (p - 1u);
}

void empty_probe(void)
{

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

	return do_spin_increment((uint64_t*)raw_counter, 0);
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

static void *spam_liteinst(void *barrier)
{
	size_t max_functions;
	char *spam_count;
	time_t delay_s;
	uint64_t delay_ns;
	char *delay;
        std::vector<liteinst::ProbeGroupInfo> probes;

	spam_count = getenv("BENCHMARK_SPAM_COUNT");
	delay	   = getenv("BENCHMARK_SPAM_DELAY");

	assert(spam_count);
	assert(delay);

	max_functions = atoll(spam_count);
	delay_ns      = atoll(delay);

	delay_s	 = delay_ns / MAX_NSEC;
	delay_ns = delay_ns % MAX_NSEC;

        auto p = liteinst::ProbeProvider::initializeGlobalProbeProvider(liteinst::ProviderType::LITEPROBES,
                                                                        nullptr, nullptr);

        liteinst::InstrumentationProvider i_provider("IProvider",
                                                     empty_probe,
                                                     empty_probe);

        p->registerInstrumentationProvider(i_provider);

	for (size_t i=0; i<max_functions; ++i) {

            char fn[80];

            snprintf(fn, sizeof(fn), "dummy_%zu", i);

                    liteinst::Coordinates coords;

                    coords.setFunction(liteinst::Function(fn));

                    coords.setProbePlacement(liteinst::ProbePlacement::ENTRY);

            auto pr = p->registerProbes(coords, "IProvider");

            for (auto pg : pr.getProbeGroupsForFunction(fn)) {
                probes.push_back(pg);
                p->deactivate(pg);
            }
	}

        pthread_barrier_wait((pthread_barrier_t*)barrier);
	while (1) {

            for (auto &pg : probes) {
                p->activate(pg);
            }
            for (auto &pg : probes) {
                p->deactivate(pg);
            }
            sleep_for(delay_s, delay_ns);
	}

	return NULL;
}
static void do_liteinst(size_t n_threads, void *counters, size_t counter_gap)
{
	pthread_t liteinst_thread;
        pthread_barrier_t barrier;

        pthread_barrier_init(&barrier, NULL, 2);

	pthread_create(&liteinst_thread, NULL, spam_liteinst, &barrier);
        pthread_barrier_wait(&barrier);

	do_base(n_threads, counters, counter_gap);
}

static int do_main(char *variant_str, char *threads, char *shm)
{
	struct variant {
		const char *name;
		void (*fn)(size_t, void *, size_t);
	};

	struct variant variants[] = {
		{ "base", do_base },
		{ "liteinst", do_liteinst },
	};

	for (size_t i=0; i<array_size(variants); ++i) {
		if (0 == strcmp(variants[i].name, variant_str)) {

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

	fprintf(stderr, "No variant %s\n", variant_str);

	return EXIT_FAILURE;
}

int main(int argc, char *argv[])
{
	if (argc < 4) {
		usage();
	}

	return do_main(argv[1], argv[2], argv[3]);
}
