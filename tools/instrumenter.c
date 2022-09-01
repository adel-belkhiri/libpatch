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


static inline bool streq(const char *A, const char *B)
{
	return 0 == strcmp(A, B);
}

struct function {
	char           *symbol;
	uintptr_t       addr;
	size_t          insns_count;
	uint64_t        cookie;
};

static struct function *get_functions(size_t *pcnt)
{
	FILE *fsymbols;
	struct function *functions;
	size_t cnt;
	size_t len;

	fsymbols = fopen(getenv("GWL_INPUT"), "r");

	cnt       = 0;
	len       = 1;
	functions = calloc(len, sizeof(*functions));

	while (!feof(fsymbols)) {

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

		if (cnt == len) {
			len      *= 2;
			functions = realloc(functions, len * sizeof(*functions));
		}

		func = &functions[cnt++];

		func->symbol        = line;
		func->insns_count   = 0;
	}

	fclose(fsymbols);

	*pcnt = cnt;

	return realloc(functions, cnt * sizeof(*functions));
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

	for (struct delayed_function *dfunc=delayed_functions; dfunc; dfunc=dfunc->next) {

		patch_op op = {
			.type             = PATCH_OP_INSTALL,
			.addr.func_sym    = dfunc->func_sym,
			.addr.insn_offset = dfunc->insn_offset,
			.probe            = dummy_probe,
		};

		ensure_patch(patch_queue, 0, &op);

		patch_commit(&results, &results_cnt);

		*failure += results_cnt;

		for (size_t i=0; i<results_cnt; ++i) {
			fputs(results[i].details, stderr);
		}

		ensure_patch(patch_drop_results, results, results_cnt);
		ensure_patch(patch_uninstall_all);
	}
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

		fn->cookie = op.cookie;
		++pending;
	}

	if (0 == pending) {
		return;
	}

	*total += pending;
	patch_commit(&results, &results_cnt);

	for (size_t r=0; r<results_cnt; ++r) {
		if (PATCH_ETRAMP == results[r].error) {

			struct delayed_function *dfunc = malloc(sizeof(*dfunc));
			bool found = false;

			for (size_t f=0; f<(*functions_cnt); ++f) {
				if (functions[f].cookie == results[r].cookie) {
					dfunc->func_sym    = functions[f].symbol;
					dfunc->insn_offset = functions[f].insns_count - 1;
					found = true;
					break;
				}
			}

			if (!found) {
				die("Can't find delayed function");
			}

			dfunc->next       = delayed_functions;
			delayed_functions = dfunc;

		} else {
			fputs(results[r].details, stderr);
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
		};

		switch (patch_queue(PATCH_FENTRY, &op)) {
		case PATCH_OK:
			functions[i].cookie = op.cookie;
			++total;
			break;
		case PATCH_EFAIL:
			/* Can't be instrumented with FENTRY (no return). */
			functions[i].cookie = -1;
			break;
		case PATCH_EDWARF:
			die("Can't resolve %s", functions[i].symbol);
			break;
		default:
			die("Unknown error %s", patch_error_string());
			break;
		}
	}

	patch_commit(&results, &results_cnt);
	patch_uninstall_all();

	*fentry_total = total;

	failure = 0;
	for (size_t ri=0; ri<results_cnt; ++ri) {
		if (PATCH_ETRAMP == results[ri].error) {

			for (size_t fi=0; fi<functions_cnt; ++fi) {
				if (functions[fi].cookie == results[ri].cookie) {

					patch_op op = {
						.type          = PATCH_OP_INSTALL,
						.addr.func_sym = functions[fi].symbol,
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

					break;
				}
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
	struct function *functions;
	size_t functions_cnt, saved_functions_cnt;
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

	functions = get_functions(&functions_cnt);

	ensure_patch(patch_init, options, array_size(options));

	failure             = 0;
	total               = 0;
	saved_functions_cnt = functions_cnt;

	fentry_failure = do_fentry_instrumentation(functions,
						   functions_cnt,
						   &fentry_total);

	while (functions_cnt) {
		do_instrumentation(functions, &functions_cnt, &total, &failure);
	}

	do_delayed_instrumentation(&failure);

	fprintf(fresults, "%s\t%zu\t%f\t%zu\t%f\n",
		getenv("GWL_SYMBOL_OF"),
		total,
		(total - failure) / (float)total,
		saved_functions_cnt,
		(fentry_total - fentry_failure) / (float)fentry_total);

	assert(PATCH_OK == patch_fini());

	fclose(fresults);
	fclose(stderr);

	_Exit(EXIT_SUCCESS);
}
