#define _GNU_SOURCE

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

#define CLOCK		CLOCK_MONOTONIC
#define NSEC_PER_SEC	1000000000ULL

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

void sleep_for(time_t sec, long nsec)
{
	struct timespec spec;
	int err;

	assert(0 <= sec);
	assert(0 <= nsec && nsec < (long)NSEC_PER_SEC);

	(void) clock_gettime(CLOCK, &spec);

	spec.tv_sec  += sec;
	spec.tv_nsec += nsec;

	if (spec.tv_nsec >= (long)NSEC_PER_SEC) {
		spec.tv_sec  += spec.tv_nsec / NSEC_PER_SEC;
		spec.tv_nsec %= NSEC_PER_SEC;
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

static bool go = true;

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

	delay_s	 = delay_ns / NSEC_PER_SEC;
	delay_ns = delay_ns % NSEC_PER_SEC;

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
			     NULL,
			     &patch,
			     NULL);
	}

	pthread_barrier_wait(barrier);
	while (__atomic_load_n(&go, __ATOMIC_SEQ_CST)) {

		(void) patch_enable_all();
		(void) patch_commit();
		(void) patch_disable_all();
		(void) patch_commit();

		sleep_for(delay_s, delay_ns);
	}

	return NULL;
}
static void spawn_libpatch_thread(pthread_t *patch_thread)
{
	pthread_barrier_t barrier;

	pthread_barrier_init(&barrier, NULL, 2);

	pthread_create(patch_thread, NULL, spam_libpatch, &barrier);
	pthread_barrier_wait(&barrier);

}

static int do_main(long long_loop, long period)
{
	size_t loop;
	timer_t timer;
	sigset_t set;
	pthread_t patch_thread;

	if (long_loop < 0) {
		die("LOOP must be positive");
	}

	if (period < 0) {
		die("WAIT_PERIOD_NS must be positive");
	}

	loop = (size_t)long_loop;

	spawn_libpatch_thread(&patch_thread);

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

	__atomic_store_n(&go, false, __ATOMIC_SEQ_CST);
	pthread_join(patch_thread, NULL);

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
