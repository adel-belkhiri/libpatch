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

#define array_size(arr) ((sizeof(arr) / sizeof(arr[0])))

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		fflush(stderr);				\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)		\
	({					\
		patch_err err = FN(ARGS);	\
		if (PATCH_OK != err) {		\
			die("%s:%d " #FN "(): %d",	\
			    __FILE__, __LINE__,		\
			    err);			\
		}					\
	})

static inline bool streq(const char *A, const char *B)
{
	return 0 == strcmp(A, B);
}

struct function {
	char           *symbol;
	uintptr_t       addr;
	size_t          insns_count;
};

static void get_functions(FILE *fsymbols, struct function *functions, size_t *pcnt, size_t max)
{
	size_t cnt;
	size_t len;

	cnt = 0;

	while (!feof(fsymbols) && cnt < max) {

		char *line;
		size_t n;
		ssize_t m;
		struct function *func;

		line = NULL;
		n    = 0;

		m = getline(&line, &n, fsymbols);

		if (m <= 0) {
			break;
		}

		line[m - 1] = '\0';

		func = &functions[cnt++];

		func->symbol      = line;
		func->insns_count = 0;
	}

	*pcnt = cnt;
}

static void dummy_probe(struct patch_probe_context *ctx, bool post_or_ret)
{
	(void)ctx;
	(void)post_or_ret;
}

#define MAX_PENDING 50000

struct delayed_function {
	struct delayed_function *next;
	char *func_sym;
	size_t insn_offset;
};

struct delayed_function *delayed_functions;

static void do_delayed_instrumentation(uint64_t *failure)
{
	patch_result *results;
	size_t results_cnt;

	for (struct delayed_function *dfunc=delayed_functions; dfunc;) {

		patch_op op = {
			.type             = PATCH_OP_INSTALL,
			.addr.func_sym    = dfunc->func_sym,
			.addr.insn_offset = dfunc->insn_offset,
			.probe            = dummy_probe,
		};
		struct delayed_function *next;

		ensure_patch(patch_queue, 0, &op);

		patch_commit(&results, &results_cnt);

		*failure += results_cnt;

		ensure_patch(patch_drop_results, results, results_cnt);
		ensure_patch(patch_uninstall_all);

		next = dfunc->next;

		free(dfunc);

		dfunc = next;
	}

	delayed_functions = NULL;
}

static void do_instrumentation(struct function *functions, size_t *functions_cnt, uint64_t *total, uint64_t *failure)
{
	patch_result *results;
	size_t results_cnt;
	size_t pending;

	pending = 0;

	for (size_t i=0; i<(*functions_cnt) && pending < MAX_PENDING; ++i) {

	again: { }
		struct function *fn = &functions[i];
		patch_op op = {
			.type             = PATCH_OP_INSTALL,
			.addr.func_sym    = fn->symbol,
			.addr.insn_offset = fn->insns_count++,
			.probe            = dummy_probe,
			.data             = fn,
		};

		if (PATCH_OK != patch_queue(0, &op)) {

			if (*functions_cnt == 1) {
				*functions_cnt = 0;
				return;
			}

			if (i == *functions_cnt - 1) {
				--(*functions_cnt);
				break;
			}

			functions[i] = functions[*functions_cnt - 1];
			--(*functions_cnt);

			goto again;
		}

		++pending;
	}

	if (0 == pending) {
		return;
	}

	*total += pending;
	patch_commit(&results, &results_cnt);

	for (size_t r=0; r<results_cnt; ++r) {
		if (PATCH_ETRAMP == results[r].error) {

			struct delayed_function *dfunc;
			struct function *fn;

			dfunc = malloc(sizeof(*dfunc));
			fn    = results[r].data;

			dfunc->func_sym    = fn->symbol;
			dfunc->insn_offset = fn->insns_count - 1;

			dfunc->next       = delayed_functions;
			delayed_functions = dfunc;

		} else {
			*failure += 1;
		}
	}

	ensure_patch(patch_drop_results, results, results_cnt);

	patch_uninstall_all();
}

static uint64_t do_fentry_instrumentation(struct function *functions,
					  size_t functions_cnt,
					  size_t *fentry_total)
{
	patch_result *results;
	size_t results_cnt;
	size_t total;
	size_t failure;

	total = 0;
	for (size_t i=0; i<functions_cnt; ++i) {

		patch_op op = {
			.type             = PATCH_OP_INSTALL,
			.addr.func_sym    = functions[i].symbol,
			.probe            = dummy_probe,
			.data             = &functions[i]
		};

		patch_err err;

		err = patch_queue(PATCH_FENTRY, &op);

		switch (err) {
		case PATCH_OK:
			++total;
			break;
		case PATCH_EFAIL:
			/*
			 * Can't be instrumented with FENTRY.  Probably no
			 * return in function.
			 */
			break;
		case PATCH_EDWARF:
			die("Can't resolve %s", functions[i].symbol);
			break;
		default:
			die("Unknown error %d", err);
			break;
		}
	}

	patch_commit(&results, &results_cnt);
	patch_uninstall_all();

	*fentry_total = total;

	failure = 0;
	for (size_t ri=0; ri<results_cnt; ++ri) {
		if (PATCH_ETRAMP == results[ri].error) {

			struct function *fn = results[ri].data;

			patch_op op = {
				.type          = PATCH_OP_INSTALL,
				.addr.func_sym = fn->symbol,
				.probe         = dummy_probe,
			};

			patch_result *tmp_result;
			size_t        tmp_result_cnt;

			ensure_patch(patch_queue, PATCH_FENTRY, &op);

			if (PATCH_OK != patch_commit(&tmp_result, &tmp_result_cnt)) {
				++failure;
			} else {
				patch_uninstall_all();
			}
		} else {
			++failure;
		}
	}

	patch_drop_results(results, results_cnt);

	return failure;
}

__attribute__((constructor))
static void init(void)
{
	FILE *fresults;
	FILE *fsymbols;
	struct function *functions;
	size_t max_fn;
	size_t functions_cnt;
	patch_opt options[] = {
		{
			.what = PATCH_OPT_DEBUG_PATH_STR,
			.str  = getenv("GWL_DEBUG_PATH"),
		},
		{
			.what = PATCH_OPT_FILTER_MODULE_STR,
			.str  = getenv("GWL_SYMBOL_OF")
		}
	};
	uint64_t fentry_total;
	uint64_t fentry_failure;
	uint64_t total;
	uint64_t failure;

	unsetenv("LD_PRELOAD");

	fresults  = fopen(getenv("GWL_RESULTS"), "w");
	stderr    = freopen(getenv("GWL_ERROR"), "w", stderr);
	fsymbols  = fopen(getenv("GWL_INPUT"), "r");

	assert(fsymbols);

	max_fn    = 1000;
	functions = calloc(max_fn, sizeof(struct function));

	failure             = 0;
	total               = 0;
	fentry_total        = 0;
	fentry_failure      = 0;
	functions_cnt       = 0;

	ensure_patch(patch_init, options, array_size(options));
	while (1) {

		size_t cnt;

		get_functions(fsymbols, functions, &cnt, max_fn);

		if (0 == cnt) {
			break;
		}

		fprintf(stderr, "instrumenting %zu functions ..\n", cnt);

		functions_cnt += cnt;

		fentry_failure = do_fentry_instrumentation(functions, cnt,
							   &fentry_total);

		patch_gc(PATCH_GC_PFLOW, 0);

		do {
			do_instrumentation(functions, &cnt, &total, &failure);
			patch_gc(PATCH_GC_PFLOW, 0);
			printf("left %zu ..\n", cnt);
		} while (cnt > 0);

		fprintf(stderr, "instrumenting delayed ..\n");

		do_delayed_instrumentation(&failure);
		patch_gc(PATCH_GC_ALL, 0);
	}
	ensure_patch(patch_fini);

	fclose(fsymbols);

	fprintf(fresults, "%s\t%zu\t%f\t%zu\t%f\n",
		getenv("GWL_SYMBOL_OF"),
		total,
		(total - failure) / (float)total,
		functions_cnt,
		(fentry_total - fentry_failure) / (float)fentry_total);

	fclose(fresults);
	fclose(stderr);

	_Exit(EXIT_SUCCESS);
}
