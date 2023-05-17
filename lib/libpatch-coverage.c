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

#include <capstone.h>

#include <libpatch/patch.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		fflush(stderr);				\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (PATCH_OK != status) {		\
			die("%s:%d " #FN "(): %d",	\
			    __FILE__, __LINE__,		\
			    status);			\
		}					\
	})

static bool get_function(FILE *fsymbols, const char *module,
			 char **func, uptr *func_addr, size_t *func_size)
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

	ensure_patch(patch_resolve,
		     module, line,
		     func_addr, func_size);

	*func = line;

	return true;
}

static void dummy_probe(struct patch_exec_context *ctx, u8 post_or_ret)
{
	(void) ctx;
	(void) post_or_ret;
}

__attribute__((constructor))
static void init(void)
{
	csh disassembler;
	cs_err disasm_err;
	FILE *fresults;
	FILE *fsymbols;
	const char *symbol_of;
	u64 total, success;
	struct patch_option options[] = {
		{
			.type    = PATCH_OPT_DEBUG_PATH_STRING,
			.string  = getenv("COV_DEBUG_PATH"),
		},
	};

	unsetenv("LD_PRELOAD");

	fresults  = fopen(getenv("COV_RESULTS"), "w");
	stderr    = freopen(getenv("COV_ERROR"), "w", stderr);
	fsymbols  = fopen(getenv("COV_INPUT"), "r");
	symbol_of = getenv("COV_SYMBOL_OF");

	assert(fsymbols);

	success = 0;
	total   = 0;

	ensure_patch(patch_init, options, array_size(options));

	disasm_err = cs_open(CS_ARCH_X86,
			     CS_MODE_64,
			     &disassembler);

	if (disasm_err) {
		die("can not open diassembler: %s\n",
		    cs_strerror(disasm_err));
	}

	while (true)  {

		char *func;
		uptr func_addr;
		size_t func_size;
		cs_insn *insns;
		size_t insns_cnt;

		if (!get_function(fsymbols, symbol_of,
				  &func, &func_addr, &func_size)) {
			break;
		}

		insns_cnt = cs_disasm(disassembler,
				      cast(const u8 *, func_addr),
				      func_size,
				      func_addr,
				      0,
				      &insns);

		if (insns_cnt <= 0) {
			die("no instruction in function %s: %s",
			    func, cs_strerror(cs_errno(disassembler)));
		}

		for (size_t k=0; k<insns_cnt; ++k) {

			patch_t patch;

			struct patch_location location = {
				.type             = PATCH_LOCATION_ADDRESS,
				.direction        = PATCH_LOCATION_FORWARD,
				.algorithm        = PATCH_LOCATION_FIRST,
				.address = insns[k].address,
			};

			struct patch_exec_model exec_model = {
				.type                    = PATCH_EXEC_MODEL_PROBE,
				.probe.read_registers    = 0,
				.probe.write_registers   = 0,
				.probe.clobber_registers = PATCH_REGS_ALL,
				.probe.procedure         = &dummy_probe,
			};

			++total;

			switch (patch_make(&location,
					   &exec_model,
					   PATCH_ABI_OS,
					   &patch,
					   NULL)) {
			case PATCH_OK:
				++success;
				ensure_patch(patch_drop, patch);
				break;

			case PATCH_ERR_LOCATION:
				die("could not locate function: %s", func);
				break;
			default:
				break;
			}
		}
	}

	ensure_patch(patch_fini);

	cs_close(&disassembler);

	fclose(fsymbols);

	fprintf(fresults,
		"Total:   %zu\n"
		"Success: %zu (%.2f%%)\n",
		total,
		success, 100 * success / cast(double, total));

	fclose(fresults);
	fclose(stderr);

	_Exit(EXIT_SUCCESS);
}
