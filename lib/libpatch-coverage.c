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

static enum patch_iterate coverage(void *nil,
				   const char *func,
				   uptr func_addr, size_t func_size)
{
	(void) nil;

	size_t insns_cnt;
	size_t success;
	cs_insn *insns;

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

	success = 0;
	for (size_t k=0; k<insns_cnt; ++k) {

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

	cs_free(insns, insns_cnt);

	fprintf(results_file,
		"%s\t%lx\t%zu\t%zu\t%zu\n",
		func,
		func_addr,
		func_size,
		insns_cnt,
		success);

	return PATCH_ITERATE_CONTINUE;
}


__attribute__((constructor))
static void init(void)
{
	cs_err disasm_err;
	const char *symbol_of;
	const char *output;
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

	patch_module_iterate(symbol_of,
			     cast(void*, disassembler),
			     coverage);

	ensure_patch(patch_fini);

	cs_close(&disassembler);

	fflush(results_file);
	fflush(stderr);

	_Exit(EXIT_SUCCESS);
}
