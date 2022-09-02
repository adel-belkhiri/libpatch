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

#define likely(x)   __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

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

struct ret_info {
	uint64_t start_time;
};

struct ret_stack {
	size_t cnt;
	size_t len;
	struct ret_info infos[];
};

struct jmp_entry {
	struct jmp_entry *next;
	void *env;
	size_t index;
};

static FILE *fout;
static FILE *fsymbols;

static __thread struct ret_stack *ret_stack;
static __thread struct jmp_entry *jmp_list;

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
	size_t i;
	struct jmp_entry *entry;

	if (!ret_stack) {
		return;
	}

	entry = find_jmp_entry(env);

	if (!entry) {
		entry = make_jmp_entry(env);
	}

	entry->index = ret_stack->cnt;
}

static void unwind_to_index(void *env)
{
	struct jmp_entry *entry;
	size_t current_cnt;

	if (!ret_stack) {
		return;
	}

	entry = find_jmp_entry(env);

	if (unlikely(!entry)) {
		die("Unwinding to unknown location");
	}

	current_cnt = ret_stack->cnt;

	if (unlikely(current_cnt < entry->index)) {
		die("Bad unwinding index");
	}

	if (unlikely(PATCH_OK != patch_unwind(entry->index))) {
		die("Bad synchronization of stack with libpatch");
	}

	ret_stack->cnt = entry->index;
}

/* From uftrace. */
#define NSEC_PER_SEC  1000000000
static uint64_t gettime(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

static void mcount_entry(struct patch_probe_context *ctx)
{
	struct ret_info *info;

	if (NULL == ret_stack) {
		ret_stack = make_ret_stack(128);
	} else if (ret_stack->cnt == ret_stack->len) {
		expand_ret_stack(&ret_stack);
	}

	info = &ret_stack->infos[ret_stack->cnt++];

	info->start_time = gettime();

	for (size_t i=0; i<2*(ret_stack->cnt - 1); ++i) {
		fputc(' ', fout);
	}

	fprintf(fout, "%s() {\n",
		(char*)ctx->user_data);
}

static void mcount_exit(struct patch_probe_context *ctx)
{
	(void)ctx;

	struct ret_info *info;

	if (unlikely(NULL == ret_stack || ret_stack->cnt < 1)) {
		die("mcount_exit before mcount_entry!");
	}

	info = &ret_stack->infos[--ret_stack->cnt];

	for (size_t i=0; i<2*ret_stack->cnt; ++i) {
		fputc(' ', fout);
	}

	fprintf(fout, "} [%lu ns]\n",
		gettime() - info->start_time);
}

__attribute__((flatten))
static void mcount(struct patch_probe_context *ctx, bool post)
{
	if (post) {
		mcount_exit(ctx);
	} else {
		mcount_entry(ctx);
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
	char *setjmps[] = {
		"setjmp",
		"__sigsetjmp"
	};

	char *longjmps[] = {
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
			die("Errow while patching setjmp/longjmp: %s",
			    results[i].details);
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

		switch (patch_queue(PATCH_FENTRY, &op)) {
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
			die("Unknown error %s", patch_error_string());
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
		(total - failure) / (float)total);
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
