/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#define _GNU_SOURCE
#include <assert.h>
#include <limits.h>
#include <setjmp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <dlfcn.h>

#include <libpatch/patch.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winline"
#define LTTNG_UST_TRACEPOINT_CREATE_PROBES
#define LTTNG_UST_TRACEPOINT_DEFINE
#include "./ftrace-tracepoint.h"
#pragma GCC diagnostic pop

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

struct jmp_entry {
	struct jmp_entry *next;
	void *env;
	size_t index;
};

static FILE *fout;
static FILE *fsymbols;

static __thread size_t stack_index = 0;
static __thread struct jmp_entry *jmp_list;

static struct jmp_entry *find_jmp_entry(void *env)
{
	for (struct jmp_entry *entry=jmp_list; entry; entry=entry->next) {
		if (entry->env == env) {
			return entry;
		}
	}

	return NULL;
}

static struct jmp_entry *make_jmp_entry(void *env)
{
	struct jmp_entry *entry;

	entry      = malloc(sizeof(*entry));
	entry->env = env;

	entry->next = jmp_list;
	jmp_list    = entry;

	return entry;
}

static void mark_jmpbuf_index(void *env)
{
	struct jmp_entry *entry;

	entry = find_jmp_entry(env);

	if (!entry) {
		entry = make_jmp_entry(env);
	}

	entry->index = stack_index;
}

static void unwind_to_index(void *env)
{
	struct jmp_entry *entry;
	size_t current_cnt;

	entry = find_jmp_entry(env);

	if (unlikely(!entry)) {
		die("Unwinding to unknown location");
	}

	current_cnt = stack_index;

	if (unlikely(current_cnt < entry->index)) {
		die("Bad unwinding index");
	}

	if (unlikely(PATCH_OK != patch_unwind(entry->index))) {
		die("Bad synchronization of stack with libpatch");
	}

	stack_index = entry->index;
}

__attribute__((flatten))
static void mcount(struct patch_probe_context *ctx, bool post)
{
	if (post) {
		--stack_index;
		lttng_ust_tracepoint(ftrace, pop);
	} else {
		++stack_index;
		lttng_ust_tracepoint(ftrace, push, (const char *)ctx->user_data);
	}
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

	snprintf(symbol_of, sizeof(symbol_of), ".+/(%s|libc.+)$",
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

static void on_setjmp(struct patch_probe_context *ctx, bool entry)
{
	(void)entry;
	mark_jmpbuf_index((void*)ctx->gregs[PATCH_X86_64_RDI]);
}

static void on_longjmp(struct patch_probe_context *ctx, bool entry)
{
	(void)entry;
	unwind_to_index((void*)ctx->gregs[PATCH_X86_64_RDI]);
}

static void install_setjmp(void)
{
	const char *setjmps[] = {
		"setjmp",
		"__sigsetjmp"
	};

	const char *longjmps[] = {
		"longjmp",
		"siglongjmp"
	};

	patch_result *results;
	size_t results_cnt;

	for (size_t i=0; i<array_size(setjmps); ++i) {
		patch_op op = {
			.type          = PATCH_OP_INSTALL,
			.probe         = on_setjmp,
			.addr.func_sym = setjmps[i],
			.addr.insn_offset = 0,
		};

		ensure_patch(patch_queue, 0, &op);
	}

	for (size_t i=0; i<array_size(longjmps); ++i) {
		patch_op op = {
			.type          = PATCH_OP_INSTALL,
			.probe         = on_longjmp,
			.addr.func_sym = longjmps[i],
			.addr.insn_offset = 0,
		};

		ensure_patch(patch_queue, 0, &op);
	}

	patch_commit(&results, &results_cnt);

	for (size_t i=0; i<results_cnt; ++i) {
		if (PATCH_EEXIST != results[i].error) {
			die("Errow while patching setjmp/longjmp: %d",
			    results[i].error);
		}
	}

	patch_drop_results(results, results_cnt);
}

static void install(void)
{
	char *func;
	size_t n;
	ssize_t m;
	patch_result *results;
	size_t results_cnt;
	size_t total, failure;

	install_setjmp();

	func = NULL;
	n    = 0;

	total = 0;
	while (!feof(fsymbols)) {

		patch_op op = {
			.type          = PATCH_OP_INSTALL,
			.probe         = mcount,
		};

		patch_err err;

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
		op.free_user     = free;

		err = patch_queue(PATCH_FENTRY, &op);

		switch (err) {
		case PATCH_OK:
			++total;
			break;
		case PATCH_EFAIL:
			/* Can't be instrumented because no return. */
			free(op.user_data);
			break;
		case PATCH_EDWARF:
			die("Can't resolve %s", func);
			break;
		default:
			die("Unknown error %d", err);
			break;
		}
	}

	patch_commit(&results, &results_cnt);
	patch_drop_results(results, results_cnt);

	failure = results_cnt;

	free(func);
	fclose(fsymbols);

	fprintf(fout, "Successfully instrument %zu functions out of %zu (%f%%)\n",
		total - failure,
		total,
		(total - failure) / (double)total);
}

__attribute__((destructor))
static void fini(void)
{
	fclose(fout);
	patch_fini();
}

__attribute__((constructor))
static void entrypoint(void)
{
	unsetenv("LD_PRELOAD");

	init();
	install();
	fflush(fout);
}
