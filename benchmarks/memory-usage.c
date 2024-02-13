#define _GNU_SOURCE
#include <assert.h>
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

#include <dlfcn.h>

#include <libpatch/patch.h>

#include "sys/io.h"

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

static uptr find_dummy(size_t k)
{
	char func[80];
	void *dummy;

	snprintf(func, sizeof(func), "dummy_%zu", k);

	dummy = dlsym(RTLD_DEFAULT, func);

	assert(dummy);

	return cast(uptr, dummy);
}

static void do_patching(size_t from, size_t to)
{
	for (size_t i=from; i<to; ++i) {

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

		(void) patch_enable(patch);
	}

	(void) patch_commit();
}

#define MAX_DUMMY 32768

int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;
	size_t i;
	size_t min, max;
	char buf;

	if (argc < 3) {
		die("Usage: memory-usage MIN MAX\n");
	}

	min = (size_t)atoll(argv[1]);
	max = (size_t)atoll(argv[2]);

	assert(max <= MAX_DUMMY);

	ensure_patch(patch_init, NULL, 0);

	safe_read(STDIN_FILENO, &buf, sizeof(buf));
	do_patching(0, min);
	safe_write(STDOUT_FILENO, &buf, sizeof(buf));

	i = min;
	while (i < max) {
		safe_read(STDIN_FILENO, &buf, sizeof(buf));
		do_patching(i, 2 * i);
		safe_write(STDOUT_FILENO, &buf, sizeof(buf));
		i *= 2;
	}

	safe_read(STDIN_FILENO, &buf, sizeof(buf));
	safe_write(STDOUT_FILENO, &buf, sizeof(buf));

	ensure_patch(patch_fini);

	return EXIT_SUCCESS;
}
