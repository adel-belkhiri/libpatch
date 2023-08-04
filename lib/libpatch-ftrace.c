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
#include <libpatch/tools.h>

#if defined(__GNUC__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Winline"
#elif defined(__clang__)
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wgnu-folding-constant"
#endif

#define LTTNG_UST_TRACEPOINT_CREATE_PROBES
#define LTTNG_UST_TRACEPOINT_DEFINE
#include "lib/ftrace-tracepoint.h"

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(__clang__)
#pragma clang diagnostic pop
#endif

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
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

static void print_patch_error(struct patch_error *error)
{
	if (NULL == error) {
		struct patch_error last_error;
		patch_last_error(&last_error);
		print_patch_error(&last_error);
		return;
	}

	for (; error; error=error->next) {
		fprintf(stderr,
			"#:code %d #:origin %s #:irritant %s #:message %s\n",
			error->code,
			error->origin,
			error->irritant,
			error->message);
	}
}

static void print_patch_location_results(struct patch_location_results *results)
{
	for (size_t k=0; k<results->results_count; ++k) {
		fprintf(stderr, "candidate %p:\n",
			(void*)results->results[k].candidate);
		print_patch_error(results->results[k].error);
	}
}

static bool resolve_function(const char *module, const char *func_sym, uptr *func_addr)
{
	patch_status result = patch_resolve(module, func_sym, func_addr, NULL);

	if (PATCH_OK == result) {
		return true;
	}

	print_patch_error(NULL);

	return false;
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
		die("unwinding to unknown location");
	}

	current_cnt = stack_index;

	if (unlikely(current_cnt < entry->index)) {
		die("bad unwinding index");
	}

	if (unlikely(PATCH_OK != patch_unwind(entry->index))) {
		die("bad synchronization of stack with libpatch");
	}

	stack_index = entry->index;

	lttng_ust_tracepoint(ftrace, unwind, stack_index);
}

__attribute__((flatten))
static void ftrace_mcount(struct patch_exec_context *ctx, u8 post)
{
	if (post) {
		--stack_index;
		lttng_ust_tracepoint(ftrace, pop, ctx->user_data);
	} else {
		++stack_index;
		lttng_ust_tracepoint(ftrace, push, ctx->user_data);
	}
}

static void init(void)
{
	struct patch_option options[] = {
		{
			.type   = PATCH_OPT_DEBUG_PATH_STRING,
			.string = getenv("FTRACE_DEBUG_PATH"),
		},
	};

	char *out_path;
	patch_status err;

	out_path = getenv("FTRACE_OUT");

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

	err = patch_init(options, array_size(options));

	if (PATCH_OK != err) {
		print_patch_error(NULL);
		exit(EXIT_FAILURE);
	}
}

static void on_setjmp(struct patch_exec_context *ctx, bool entry)
{
	(void) entry;
	void *env = (void*)ctx->general_purpose_registers[PATCH_X86_64_RDI];
	mark_jmpbuf_index(env);
}

static void on_longjmp(struct patch_exec_context *ctx, bool entry)
{
	(void) entry;
	void *env = (void*)ctx->general_purpose_registers[PATCH_X86_64_RDI];
	unwind_to_index(env);
}

static void install_critical(const char *func_sym, uptr func, void *probe)
{
	struct patch_location location = {
		.type        = PATCH_LOCATION_RANGE,
		.direction   = PATCH_LOCATION_FORWARD,
		.algorithm   = PATCH_LOCATION_FIRST,
		.range.lower = func,
		.range.upper = 0,
	};

	struct patch_exec_model exec_model = {
		.type                    = PATCH_EXEC_MODEL_PROBE,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.procedure         = probe
	};

	patch_t patch;
	patch_status err;
	struct patch_location_results results;

	err = patch_make(&location,
			 &exec_model,
			 PATCH_ABI_OS,
			 &patch,
			 &results);

	if (PATCH_OK != err) {
		fprintf(stderr, "Could not patch critical function %s\n",
			func_sym);
		print_patch_location_results(&results);
		patch_drop_location_results(&results);
		return;
	}

	patch_enable(patch);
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

	for (size_t i=0; i<array_size(setjmps); ++i) {
		uptr func;
		resolve_function("libc.so*", setjmps[i], &func);
		install_critical(setjmps[i], func, on_setjmp);
	}

	for (size_t i=0; i<array_size(longjmps); ++i) {
		uptr func;
		resolve_function("libc.so*", longjmps[i], &func);
		install_critical(longjmps[i], func, on_longjmp);
	}

	(void) patch_commit();
}

static bool try_install(const char *function_sym, uptr function)
{
	struct patch_location location = {
		.type        = PATCH_LOCATION_RANGE,
		.direction   = PATCH_LOCATION_FORWARD,
		.algorithm   = PATCH_LOCATION_FIRST,
		.range.lower = function,
		.range.upper = 0,
	};

	struct patch_exec_model exec_model = {
		.type                    = PATCH_EXEC_MODEL_PROBE_RETURN,
		.probe.read_registers    = 0,
		.probe.write_registers   = 0,
		.probe.clobber_registers = PATCH_REGS_ALL,
		.probe.procedure         = &ftrace_mcount,
		.probe.user_data         = strdup(function_sym),
		.probe.free_user_data    = free,
	};

	patch_status err;
	patch_t patch;
	struct patch_location_results results;

	err = patch_make(&location,
			 &exec_model,
			 PATCH_ABI_OS,
			 &patch,
			 &results);

	if (PATCH_OK != err) {
		fprintf(stderr,
			"Could not patch function %s\n",
			function_sym);
		print_patch_location_results(&results);
		patch_drop_location_results(&results);
		free(exec_model.probe.user_data);
	}

	return PATCH_OK == err;
}

static void install(void)
{
	char *func;
	char *symbol_of;
	size_t n;
	ssize_t m;
	size_t total, success, failure, unresolve;

	install_setjmp();

	symbol_of = getenv("FTRACE_SYMBOL_OF");

	func = NULL;
	n    = 0;

	total     = 0;
	success   = 0;
	failure   = 0;
	unresolve = 0;
	while (!feof(fsymbols)) {

		uptr func_address;

		m = getline(&func, &n, fsymbols);

		if (m <= 0) {
			break;
		}

		func[m - 1] = '\0';

		if (0 == strcmp(func, "")) {
			continue;
		}

		++total;

		if (resolve_function(symbol_of, func, &func_address)) {
			if (try_install(func, func_address)) {
				++success;
			} else {
				++failure;
			}
		} else {
			++unresolve;
		}
	}

	(void) patch_commit();

	free(func);
	fclose(fsymbols);

	fprintf(fout,
		"Total:      %4zu \n"
		"Success:    %4zu (%.2f%%)\n"
		"Failure:    %4zu (%.2f%%)\n"
		"Unresolved: %4zu (%.2f%%)\n",
		total,
		success, 100 * success / cast(double, total),
		failure, 100 * failure / cast(double, total),
		unresolve, 100 * unresolve / cast(double, total));
}

__attribute__((destructor))
static void fini(void)
{
	(void) fclose(fout);
	(void) patch_fini();
}

__attribute__((constructor))
static void entrypoint(void)
{
	unsetenv("LD_PRELOAD");

	init();
	install();
	fflush(fout);
}
