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

#include <libpatch/patch.h>

#include "dummy.h"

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

#ifdef WITHOUT_PATCH
int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	pause();

	return EXIT_SUCCESS;
}
#else
static void do_patching(size_t from, size_t to)
{
	char func[80];

	patch_op op = {
		.type  = PATCH_OP_INSTALL,
		.probe = empty_probe,
	};
	patch_result *results;
	size_t results_cnt;

	for (size_t i=from; i<to; ++i) {
		snprintf(func, sizeof(func), "dummy_%d", i);
		op.addr.func_sym    = func;
		op.addr.insn_offset = 0;
		ensure_patch(patch_queue, 0, &op);
	}

	ensure_patch(patch_commit, &results, &results_cnt);
	ensure_patch(patch_drop_results, results, results_cnt);
	ensure_patch(patch_gc, PATCH_GC_DFUNC | PATCH_GC_OLX, 0);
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

	read(STDIN_FILENO, &buf, sizeof(buf));
	do_patching(0, min);
	write(STDOUT_FILENO, &buf, sizeof(buf));

	i = min;
	while (i < max) {
		read(STDIN_FILENO, &buf, sizeof(buf));
		do_patching(i, 2 * i);
		write(STDOUT_FILENO, &buf, sizeof(buf));
		i *= 2;
	}

	read(STDIN_FILENO, &buf, sizeof(buf));
	write(STDOUT_FILENO, &buf, sizeof(buf));

	ensure_patch(patch_fini);

	return EXIT_SUCCESS;
}
#endif
