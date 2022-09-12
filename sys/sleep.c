/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <errno.h>
#include <time.h>

#include "sys/sleep.h"

#define CLOCK CLOCK_MONOTONIC

#define MAX_NSEC 1000000000

void sleep_for(time_t sec, long nsec)
{
	struct timespec spec;
	int err;

	assert(0 <= sec);
	assert(0 <= nsec && nsec < MAX_NSEC);

	if (unlikely(clock_gettime(CLOCK, &spec) < 0)) {
		panic("clock_gettime() - %m");
	}

	spec.tv_sec  += sec;
	spec.tv_nsec += nsec;

	if (spec.tv_nsec >= MAX_NSEC) {
		spec.tv_sec  += spec.tv_nsec / MAX_NSEC;
		spec.tv_nsec %= MAX_NSEC;
	}

	while (0 != (err = clock_nanosleep(CLOCK, TIMER_ABSTIME, &spec, NULL))) {

		if (unlikely(EINTR != err)) {
			panic("clock_nanosleep() - %s",
			      strerror(err));
		}
	}
}
