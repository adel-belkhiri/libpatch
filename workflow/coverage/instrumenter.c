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

static void dummy_probe(struct patch_probe_context *ctx)
{
	(void) ctx;
}

#define MAX_PENDING 50000

static void do_instrumentation(struct function *functions, size_t *functions_cnt, uint64_t *total, uint64_t *failure)
{
	patch_result *results;
	size_t results_cnt;
	size_t pending;
	struct pending_function {
		struct function *func;
		uint64_t cookie;
	};

	pending = 0;

	for (size_t i=0; i<(*functions_cnt) && pending < MAX_PENDING; ++i) {

	again:
		struct function *fn = &functions[i];
		patch_op op = {
			.type             = PATCH_OP_INSTALL,
			.addr.func_sym    = fn->symbol,
			.addr.insn_offset = fn->insns_count++,
			.probe            = dummy_probe,
		};

		if (PATCH_OK != patch_queue(0, &op)) {
			functions[i] = functions[*functions_cnt - 1];
			--(*functions_cnt);

			if (*functions_cnt == 0) {
				break;
			}

			goto again;
		}

		++pending;
		*total += 1;
	}

	patch_commit(&results, &results_cnt);

	*failure += results_cnt;

	for (size_t i=0; i<results_cnt; ++i) {
		fputs(results[i].details, stderr);
	}

	ensure_patch(patch_drop_results, results);

	patch_uninstall_all();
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
	};
	uint64_t total;
	uint64_t failure;

	unsetenv("LD_PRELOAD");

	fresults  = fopen(getenv("GWL_RESULTS"), "w");
	stderr    = fopen(getenv("GWL_ERROR"), "w");
	functions = get_functions(&functions_cnt);

	ensure_patch(patch_init, options, array_size(options));

	failure             = 0;
	total               = 0;
	saved_functions_cnt = functions_cnt;

	for (size_t i=0; i<functions_cnt; ++i) {

		patch_op op = {
			.type             = PATCH_OP_INSTALL,
			.addr.func_sym    = functions[i].symbol,
			.addr.insn_offset = 0,
			.probe            = dummy_probe,
		};

		if (PATCH_OK != patch_queue(0, &op)) {
			die("Can't resolve %s", functions[i].symbol);
		}

		patch_cancel(op.cookie);
	}

	while (functions_cnt) {
		do_instrumentation(functions, &functions_cnt, &total, &failure);
	}

	fprintf(fresults, "%s\t%f\t%zu\t%zu\n",
		getenv("GWL_SYMBOL_OF"),
		(total - failure) / (float)total,
		total,
		saved_functions_cnt);

	ensure_patch(patch_fini);

	fclose(fresults);
	fclose(stderr);

	_Exit(EXIT_SUCCESS);
}
