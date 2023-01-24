/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>

#include <libpatch/patch.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		fflush(stderr);				\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_err err = FN(ARGS);		\
		if (PATCH_OK != err) {			\
			die("%s:%d " #FN "(): %d",	\
			    __FILE__, __LINE__,		\
			    err);			\
		}					\
	})

struct function {
	char           *symbol;
	uintptr_t       addr;
	size_t          insns_count;
};

static bool get_function(FILE *fsymbols, struct function *func)
{
	char *line;
	size_t n;
	ssize_t m;
again:
	if (feof(fsymbols)) {
		return false;
	}

	line = NULL;
	n    = 0;

	m = getline(&line, &n, fsymbols);

	if (m <= 0) {
		goto again;
	}

	line[m - 1] = '\0';

	func->symbol      = line;
	func->insns_count = 0;

	return true;
}

static void dummy_probe(struct patch_probe_context *ctx, bool post_or_ret)
{
	(void)ctx;
	(void)post_or_ret;
}

static void do_instrumentation(struct function *fn,
			       uint64_t *ptotal,
			       uint64_t *pfailure)
{
	size_t total;
	size_t failure;
	patch_op op = {
		.type             = PATCH_OP_INSTALL,
		.addr.func_sym    = fn->symbol,
		.addr.insn_offset = 0,
		.probe            = dummy_probe,
	};

	total   = *ptotal;
	failure = *pfailure;
	while (PATCH_OK == patch_queue(0, &op)) {

		patch_result *results;
		size_t results_cnt;

		patch_commit(&results, &results_cnt);

		failure += results_cnt;

		++total;
		++op.addr.insn_offset;

		ensure_patch(patch_drop_results, results, results_cnt);

		ensure_patch(patch_uninstall_all);
		ensure_patch(patch_gc, PATCH_GC_PFLOW, 0);
	}

	*ptotal   = total;
	*pfailure = failure;
}

static int do_fentry_instrumentation(struct function *func)
{
	patch_result *results;
	size_t results_cnt;

	patch_op op = {
		.type             = PATCH_OP_INSTALL,
		.addr.func_sym    = func->symbol,
		.probe            = dummy_probe,
	};

	patch_err err;

	err = patch_queue(PATCH_FENTRY, &op);

	switch (err) {
	case PATCH_OK:
		break;
	case PATCH_EFAIL:
		return 1;
	case PATCH_EDWARF:
		die("Can't resolve %s", func->symbol);
		break;
	default:
		die("Unknown error %d", err);
		break;
	}

	patch_commit(&results, &results_cnt);
	patch_drop_results(results, results_cnt);

	return results_cnt;
}

__attribute__((constructor))
static void init(void)
{
	FILE *fresults;
	FILE *fsymbols;
	struct function func;
	patch_opt options[] = {
		{
			.what = PATCH_OPT_DEBUG_PATH_STR,
			.str  = getenv("COV_DEBUG_PATH"),
		},
		{
			.what = PATCH_OPT_FILTER_MODULE_STR,
			.str  = getenv("COV_SYMBOL_OF")
		}
	};
	uint64_t fentry_failure;
	uint64_t total;
	uint64_t failure;
	bool do_fentry;
	size_t functions_cnt;

	unsetenv("LD_PRELOAD");

	fresults  = fopen(getenv("COV_RESULTS"), "w");
	stderr    = freopen(getenv("COV_ERROR"), "w", stderr);
	fsymbols  = fopen(getenv("COV_INPUT"), "r");

	if (getenv("COV_FENTRY")) {
		do_fentry = true;
	} else {
		do_fentry = false;
	}

	assert(fsymbols);

	failure         = 0;
	total           = 0;
	fentry_failure  = 0;
	functions_cnt   = 0;

	ensure_patch(patch_init, options, array_size(options));
	while (get_function(fsymbols, &func))  {

		functions_cnt += 1;

		if (do_fentry) {
			fentry_failure += do_fentry_instrumentation(&func);
		} else {
			do_instrumentation(&func, &total, &failure);
		}

		patch_uninstall_all();
		patch_gc(PATCH_GC_ALL, 0);

		free(func.symbol);
	}
	ensure_patch(patch_fini);

	fclose(fsymbols);

	if (do_fentry) {
		fprintf(fresults, "%zu\t%f\n",
			functions_cnt,
			(functions_cnt - fentry_failure) / (double)functions_cnt);
	} else {
		fprintf(fresults, "%zu\t%f\n",
			total,
			(total - failure) / (double)total);
	}

	fclose(fresults);
	fclose(stderr);

	_Exit(EXIT_SUCCESS);
}
