/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <assert.h>
#include <dlfcn.h>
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
#include <unistd.h>

#include <pthread.h>

#include <liteinst.hpp>

#include "sys/io.h"

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

static inline bool streq(const char *A, const char *B)
{
    return 0 == strcmp(A, B);
}

extern "C" {
__attribute__((optimize("O0")))
uint64_t powmod(uint64_t b, uint64_t e, uint64_t m)
{
	uint64_t c;

	c = 1;
	for(size_t i=0; i<e; ++i) {
		c = (c * b) % m;
	}

	return c;
}
}

/* From uftrace. */
#define NSEC_PER_SEC  1000000000UL
static uint64_t gettime(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

static void mcount_entry(void)
{

}

static void mcount_exit(void)
{

}

__attribute__((optimize("O0")))
static double run_benchmark(size_t loop)
{
	uint64_t start, end;

	start = gettime();
	for (size_t i=0; i<loop; ++i) {

		uint64_t b, r;

		b = i % 128;

		r = powmod(b, b + 1, b + 2);

		(void)r;
	}
	end = gettime();

	return (end - start) / (double)loop;
}

__attribute__((noreturn))
static void usage(const char *prog)
{
	printf("Usage: %s TYPE LOOP THREAD\n", prog);
	exit(EXIT_FAILURE);
}

static size_t loop;

static void *do_benchmark(void *barrier)
{
	double *result;

	result = (double*)malloc(sizeof(double));

	pthread_barrier_wait((pthread_barrier_t*)barrier);
	*result = run_benchmark(loop);

	return result;
}

static void init_liteinst(bool ret)
{
    auto p = liteinst::ProbeProvider::initializeGlobalProbeProvider(liteinst::ProviderType::LITEPROBES,

                                                                    nullptr, nullptr);

    liteinst::InstrumentationProvider i_provider("IProvider",
                                                 mcount_entry,
                                                 mcount_exit);

    p->registerInstrumentationProvider(i_provider);

    liteinst::Coordinates coords;

    coords.setFunction(liteinst::Function("powmod"));

    if (ret) {
        coords.setProbePlacement(liteinst::ProbePlacement::BOUNDARY);
    } else{
        coords.setProbePlacement(liteinst::ProbePlacement::ENTRY);
    }

    auto pr = p->registerProbes(coords, "IProvider");
}

int main (int argc, char *argv[])
{
	long N_thread;
	pthread_barrier_t barrier;
	pthread_t *threads;
	double avg;
	char *type;

	switch (argc) {
	default:
		usage(argv[0]);
		break;
	case 4:
		type     = argv[1];
		loop     = atoll(argv[2]);
		N_thread = atol(argv[3]);
		break;
	}

	threads = (pthread_t*)calloc(sizeof(pthread_t), N_thread);

	/* Start base */
	if (streq("base", type)) {
	} else if (streq("liteinst", type)) {
		init_liteinst(false);
	} else if (streq("liteinst-ret", type)) {
		init_liteinst(true);
	} else {
		fprintf(stderr, "Unknown type %s\n", type);
		return EXIT_FAILURE;
	}

        pthread_barrier_init(&barrier, NULL, N_thread + 1);
	for (long i=0; i<N_thread; ++i) {
            pthread_create(&threads[i], NULL, do_benchmark, &barrier);
	}
        pthread_barrier_wait(&barrier);

	avg = 0.0f;
	for (long i=0; i<N_thread; ++i) {
		void *result;
		pthread_join(threads[i], &result);
		avg += *(double*)result;
	}

	if (!getenv("QUIET")) {
		printf("%g\n", avg / N_thread);
	}

	return EXIT_SUCCESS;
}
