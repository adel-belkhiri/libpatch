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
#include <libpatch/tools.h>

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


static void dummy_probe(struct patch_exec_context *ctx, u8 post_or_ret)
{
	(void) ctx;
	(void) post_or_ret;
}

static FILE *results_file;
static csh disassembler;

static enum patch_iterate coverage(void *count_raw,
				   const char *func,
				   uptr func_addr, size_t func_size)
{
	size_t failed_cnt;
	size_t insns_cnt;
	size_t *failed;
	cs_insn *insns;
	size_t *count;
	size_t k;

	count = count_raw;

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

	failed     = malloc(sizeof(size_t) * insns_cnt);
	failed_cnt = 0;
	for (k=0; k<insns_cnt; ++k) {

		patch_t patch;

		struct patch_location location = {
			.type             = PATCH_LOCATION_ADDRESS,
			.direction        = PATCH_LOCATION_FORWARD,
			.algorithm        = PATCH_LOCATION_FIRST,
			.address          = insns[k].address,
		};

		struct patch_exec_model exec_model = {
			.type                    = PATCH_EXEC_MODEL_PROBE,
			.probe.read_registers    = 0,
			.probe.write_registers   = 0,
			.probe.clobber_registers = 0,
			.probe.procedure         = &dummy_probe,
		};

		switch (patch_make(&location,
				   &exec_model,
				   PATCH_ABI_OS,
				   &patch,
				   NULL)) {
		case PATCH_OK:
			ensure_patch(patch_drop, patch);
			break;
		case PATCH_ERR_LOCATION:
			die("could not locate function: %s", func);
			break;
		default:
			failed[failed_cnt++] = k;
			break;
		}
	}

	if (*count) {
		fputc(',', results_file);
	}

	fprintf(results_file,
		"{\n"
		"  \"symbol\": \"%s\",\n"
		"  \"address\": %lu,\n"
		"  \"size\": %zu,\n"
		"  \"instructions\": [\n",
		func, func_addr, func_size);

	for (k=0; k<insns_cnt - 1; ++k) {
		fprintf(results_file,
			"    \"%s %s\",\n", insns[k].mnemonic, insns[k].op_str);
	}

	fprintf(results_file,
		"    \"%s %s\"\n", insns[k].mnemonic, insns[k].op_str);

	fprintf(results_file,
		"   ],\n"
		"  \"failed\": [");

	if (failed_cnt) {
		for (k=0; k<failed_cnt - 1; ++k) {
			fprintf(results_file, " %zu,", failed[k]);
		}

		fprintf(results_file, " %zu ]\n", failed[k]);
	} else {
		fprintf(results_file, "]\n");
	}

	fprintf(results_file, "}\n");

	cs_free(insns, insns_cnt);
	free(failed);

	(*count) += 1;

	return PATCH_ITERATE_CONTINUE;
}

static void module_info(void *nil, const char *name, uptr begin, uptr end)
{
	(void) nil;

	fprintf(results_file,
		"\"name\": \"%s\",\n"
		"\"begin\": %lu,\n"
		"\"end\": %lu,\n"
		"\"functions\": [\n",
		name, begin, end);
}

__attribute__((constructor))
static void init(void)
{
	const char *symbol_of;
	const char *output;
	cs_err disasm_err;
	size_t count;
	int ret;
	struct patch_option options[] = {
		{
			.type    = PATCH_OPT_DEBUG_PATH_STRING,
			.string  = getenv("LIBPATCH_COVERAGE_DEBUG_PATH"),
		},
	};

	unsetenv("LD_PRELOAD");

	symbol_of = getenv("LIBPATCH_COVERAGE_MODULE");

	output       = getenv("LIBPATCH_COVERAGE_OUTPUT");
	results_file = fopen(output, "w");

	if (!results_file) {
		die("fopen(%s): %m", output);
	}

	ensure_patch(patch_init, options, array_size(options));

	disasm_err = cs_open(CS_ARCH_X86,
			     CS_MODE_64,
			     &disassembler);
	if (disasm_err) {
		die("can not open diassembler: %s\n",
		    cs_strerror(disasm_err));
	}

	cs_option(disassembler, CS_OPT_SYNTAX, CS_OPT_SYNTAX_ATT);

	count = 0;
	fprintf(results_file, "{\n");
	if (PATCH_OK == patch_module_iterate(symbol_of,
					     &count,
					     module_info,
					     coverage)){
		ret = EXIT_SUCCESS;
		fprintf(results_file, "]\n");
	} else {
		ret = EXIT_FAILURE;
	}
	fprintf(results_file, "}\n");

	ensure_patch(patch_fini);

	cs_close(&disassembler);

	fflush(results_file);
	fflush(stdout);
	fflush(stderr);

	_Exit(ret);
}
