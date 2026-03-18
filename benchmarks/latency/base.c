#define _GNU_SOURCE

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define CLOCK		CLOCK_MONOTONIC
#define NSEC_PER_SEC	1000000000ULL

void empty_probe(void)
{

}

static uint64_t gettime(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

static timer_t make_timer(void)
{
	timer_t timer;
	struct sigevent sevp;

	memset(&sevp, '\0', sizeof(sevp));

	sevp.sigev_notify = SIGEV_SIGNAL;
	sevp.sigev_signo = SIGUSR1;

	if (timer_create(CLOCK, &sevp, &timer) < 0) {
		die("timer_create(): %m");
	}

	return timer;
}

static void setup_timer_absolute(timer_t timer, uint64_t abs_time)
{
	struct itimerspec time_spec = {
		.it_interval = {
			.tv_sec = 0,
			.tv_nsec = 0,
		},
		.it_value = {
			.tv_sec = abs_time / NSEC_PER_SEC,
			.tv_nsec = abs_time % NSEC_PER_SEC,
		},
	};

	if (0 != timer_settime(timer, TIMER_ABSTIME, &time_spec, NULL)) {
		die("timer_settime(): %m");
	}
}

static void drop_timer(timer_t timer)
{
	(void) timer_delete(timer);
}

static int do_main(long long_loop, long period)
{
	size_t loop;
	timer_t timer;
	sigset_t set;

	if (long_loop < 0) {
		die("LOOP must be positive");
	}

	if (period < 0) {
		die("WAIT_PERIOD_NS must be positive");
	}

	loop = (size_t)long_loop;

	timer = make_timer();

	sigfillset(&set);
	sigprocmask(SIG_BLOCK, &set, NULL);

	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);

	for (size_t k = 0; k < loop; ++k) {
		uint64_t target, now;

		target = gettime() + (uint64_t)period;
		setup_timer_absolute(timer, target);
	again:
		if (SIGUSR1 != sigwaitinfo(&set, NULL)) {
			if (errno == EINTR)
				goto again;
			die("sigwaitinfo(): %m");
		}
		now = gettime();
		assert(now >= target);
		printf("%" PRIu64 "\n", now - target);
	}

	drop_timer(timer);

	return EXIT_SUCCESS;
}

int main(int argc, char *argv[])
{
	if (argc < 3) {
		fprintf(stderr, "Usage: %s LOOP WAIT_PERIOD_NS\n", argv[0]);
		exit(EXIT_FAILURE);
	}

	return do_main(atol(argv[1]), atol(argv[2]));
}
