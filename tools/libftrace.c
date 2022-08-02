/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <libpatch/patch.h>

#define array_size(arr) ((sizeof(arr) / sizeof(arr[0])))

#define die(fmt, ARGS...)				\
	({						\
		fprintf(stderr, fmt "\n", ##ARGS);	\
		fflush(NULL);				\
		_Exit(EXIT_FAILURE);			\
	})

#define ensure_patch(cmd, ARGS...)				\
	({							\
		patch_err err;					\
								\
		err = cmd(ARGS);				\
								\
		if (PATCH_OK != err) {				\
			die("patch: %s", patch_error_string());	\
		}						\
	})

#define INFO(FMT, ARGS...) printf(FMT "\n", ##ARGS); fflush(stdout)

struct ret_info {
	uint64_t start_time;
};

struct ret_stack {
	size_t cnt;
	size_t len;
	struct ret_info infos[];
};

static FILE *fout;
static FILE *fsymbols;

static struct ret_stack *make_ret_stack(size_t len)
{
	struct ret_stack *stack = malloc(sizeof(struct ret_stack) +
					 sizeof(struct ret_info) * len);

	stack->cnt = 0;
	stack->len = len;

	return stack;
}

static void expand_ret_stack(struct ret_stack **stack)
{
	struct ret_stack *old, *new;

	old = *stack;

	old->len *= 2;

	new = realloc(old,
		      sizeof(struct ret_stack) +
		      sizeof(struct ret_info) * old->len);

	*stack = new;
}

/* From uftrace. */
#define NSEC_PER_SEC  1000000000
static uint64_t gettime(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

__attribute__((flatten))
static void mcount_entry(struct patch_probe_context *ctx, void **tls)
{
	struct ret_info *info;
	struct ret_stack *ret_stack;

	ret_stack   = *tls;

	if (NULL == ret_stack) {
		ret_stack = make_ret_stack(128);
		*tls      = ret_stack;
	} else if (ret_stack->cnt == ret_stack->len) {
		expand_ret_stack(&ret_stack);
	}

	info = &ret_stack->infos[ret_stack->cnt++];

	info->start_time = gettime();

	#if 0
	for (size_t i=0; i<2*(ret_stack->cnt - 1); ++i) {
		fputc(' ', fout);
	}

	fprintf(fout, "%s() {\n",
		ctx->user_data);
	#endif
}

static void mcount_exit(struct patch_probe_context *ctx, void **tls)
{
	struct ret_info *info;
	struct ret_stack *ret_stack;

	(void)ctx;

	ret_stack = *tls;

	if (NULL == ret_stack || ret_stack->cnt < 1) {
		die("mcount_exit before mcount_entry!");
	}

	info = &ret_stack->infos[--ret_stack->cnt];

	#if 0
	for (size_t i=0; i<2*ret_stack->cnt; ++i) {
		fputc(' ', fout);
	}

	fprintf(fout, "} [%llu ns]\n",
		gettime() - info->start_time);
	#endif
}

static void init(void)
{
	patch_opt options[] = {
		{
			.what = PATCH_OPT_DEBUG_PATH_STR,
			.str  = getenv("FTRACE_DEBUG_PATH"),
		},
		{
			.what = PATCH_OPT_FILTER_MODULE_STR,
		}
	};

	char symbol_of[PATH_MAX];
	char *out_path;

	out_path = getenv("FTRACE_OUT");

	snprintf(symbol_of, sizeof(symbol_of), ".+/%s$",
		 getenv("FTRACE_SYMBOL_OF"));

	options[1].str = symbol_of;

	if (!out_path) {
		fout = stdout;
	} else {
		fout = fopen(out_path, "w");
	}

	fsymbols = fopen(getenv("FTRACE_SYMBOLS"), "r");

	if (!fsymbols) {
		die("%m - %s", getenv("FTRACE_SYMBOLS"));
	}

	assert(fout);

	ensure_patch(patch_init, options, array_size(options));
}

static void install(void)
{
	char *func;
	size_t n;
	ssize_t m;
	patch_result *results;
	size_t results_cnt;
	size_t total, failure;

	func = NULL;
	n    = 0;

	total = 0;
	while (!feof(fsymbols)) {

		patch_op op = {
			.type          = PATCH_OP_INSTALL,
			.probe         = mcount_entry,
			.ret_probe     = mcount_exit,
		};

		m = getline(&func, &n, fsymbols);

		if (m <= 0) {
			break;
		}

		func[m - 1] = '\0';

		if (0 == strcmp(func, "")) {
			continue;
		}

		op.addr.func_sym = func;
		op.user_data     = strdup(func);

		switch (patch_queue(PATCH_FENTRY, &op)) {
		case PATCH_OK:
			++total;
			break;
		case PATCH_EFAIL:
			/* Can't be instrumented because no return. */
			break;
		case PATCH_EDWARF:
			die("Can't resolve %s", func);
			break;
		default:
			die("Unknown error %s", patch_error_string());
			break;
		}
	}

	patch_commit(&results, &results_cnt);
	patch_drop_results(results);

	failure = results_cnt;

	free(func);
	fclose(fsymbols);

	fprintf(fout, "Successfully instrument %zu functions out of %zu (%f%%)\n",
		total - failure,
		total,
		(total - failure) / (float)total);
}

static void fini(void)
{
	fclose(fout);
	patch_fini();
}

__attribute__((constructor))
static void entrypoinpt(void)
{
	unsetenv("LD_PRELOAD");

	init();
	install();
	atexit(fini);
	fflush(fout);
}
