/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * core/coverage.c - patch_coverage(3) implementation.
 */

#include <errno.h>
#include <string.h>
#include <unistd.h>

#include <libpatch/patch.h>
#include <libpatch/tools.h>

#include "core/api.h"
#include "core/dwarf.h"
#include "core/global.h"
#include "utils/buf.h"

extern const char *arch_patch_algorithm(const struct patch_struct *patch);

static patch_status patch_coverage_json(struct dw_module *mod, FILE *out)
{
	struct dw_function **fn;
	size_t functions_count;
	size_t f;

	fprintf(out,
		"{\n"
		"\t\"name\": \"%s\",\n"
		"\t\"begin\": %lu,\n"
		"\t\"end\": %lu,\n"
		"\t\"functions\": [\n",
		mod->name,
		mod->begin,
		mod->end);

	functions_count = buf_cnt(mod->functions);

	f = 0;
	buf_for_each(fn, mod->functions) {

		struct dfunc *dfunc;
		patch_status status;

		status = disasm_func(mod->name,
				     (*fn)->sym,
				     (*fn)->addr,
				     (*fn)->size,
				     &dfunc);

		if (unlikely(PATCH_OK != status)) {
			return push_error(status,
					  "failed to disassembled function",
					  "#:module %s #:function %s",
					  mod->name, (*fn)->sym);
		}

		fprintf(out,
			"\t\t{\n"
			"\t\t\t\"symbol\": \"%s\",\n"
			"\t\t\t\"address\": %lu,\n"
			"\t\t\t\"size\": %zu,\n",
			(*fn)->sym,
			(*fn)->addr,
			(*fn)->size);
#if __x86_64__
		fprintf(out, "\t\t\t\"has-indirect-jump\": %s,\n",
			dfunc->arch.has_indirect_jump ? "true" : "false");
#endif

		fprintf(out, "\t\t\t\"instructions\": [\n");
		for (size_t k=0; k<dfunc->insns_count; ++k) {

			struct patch_struct *patch;

			struct patch_exec_model exec_model = {
				.type                    = PATCH_EXEC_MODEL_PROBE,
				.probe.read_registers    = 0,
				.probe.write_registers   = 0,
				.probe.clobber_registers = 0,
				.probe.procedure         = cast(void*,
								&patch_coverage_json),
			};

			fprintf(out,
				"\t\t\t\t{\n"
				"\t\t\t\t\t\"mnemonic\": \"%s\",\n"
				"\t\t\t\t\t\"operands\": \"%s\",\n"
				"\t\t\t\t\t\"bytes\": [ ",
				dfunc->insns[k].mnemonic,
				dfunc->insns[k].op_str);

			for (size_t b=0; b<dfunc->insns[k].size; ++b) {
				if (b + 1 != dfunc->insns[k].size ) {
					fprintf(out, "%u, ", dfunc->insns[k].bytes[b]);
				} else {
					fprintf(out, "%u", dfunc->insns[k].bytes[b]);
				}

			}

			fprintf(out, " ],\n");

			switch (make_patch(k,
					   dfunc,
					   &exec_model,
					   PATCH_ABI_OS,
					   &patch)) {
			case PATCH_OK: {
#if __x86_64__
				fprintf(out,
					"\t\t\t\t\t\"solution\": \"%s\"\n",
					arch_patch_algorithm(patch));
#endif
				drop_patch(patch);
				break;
			}
			default:
				fprintf(out, "\t\t\t\t\t\"solution\": \"none\"\n");
				break;
			}

			fprintf(out, "\t\t\t\t}");

			if (k + 1 != dfunc->insns_cnt) {
				fputc(',', out);
			}

			fputc('\n', out);
		}

		fprintf(out, "\t\t\t]\n\t\t}");

		if (f + 1 != functions_count) {
			fputc(',', out);
		}

		fputc('\n', out);

		++f;
	}

	fprintf(out, "\t]\n}\n");

	return PATCH_OK;
}

static patch_status patch_coverage_sexp(struct dw_module *mod, FILE *out)
{
	struct dw_function **fn;
	size_t functions_count;
	size_t f;

	fprintf(out,
		"(module\n"
		" #:name \"%s\"\n"
		" #:begin %lu\n"
		" #:end %lu\n"
		" #:functions\n"
		" (vector\n",
		mod->name,
		mod->begin,
		mod->end);

	functions_count = buf_cnt(mod->functions);

	f = 0;
	buf_for_each(fn, mod->functions) {

		struct dfunc *dfunc;
		patch_status status;

		status = disasm_func(mod->name,
				     (*fn)->sym,
				     (*fn)->addr,
				     (*fn)->size,
				     &dfunc);

		if (unlikely(PATCH_OK != status)) {
			return push_error(status,
					  "failed to disassembled function",
					  "#:module %s #:function %s",
					  mod->name, (*fn)->sym);
		}

		fprintf(out,
			"  (function\n"
			"   #:symbol \"%s\"\n"
			"   #:address %lu\n"
			"   #:size %zu\n",
			(*fn)->sym,
			(*fn)->addr,
			(*fn)->size);
#if __x86_64__
		fprintf(out, "   #:has-indirect-jump? #%c\n",
			dfunc->arch.has_indirect_jump ? 't' : 'f');
#endif

		fprintf(out,
			"   #:instructions\n"
			"   (vector\n");
		for (size_t k=0; k<dfunc->insns_count; ++k) {

			struct patch_struct *patch;

			struct patch_exec_model exec_model = {
				.type                    = PATCH_EXEC_MODEL_PROBE,
				.probe.read_registers    = 0,
				.probe.write_registers   = 0,
				.probe.clobber_registers = 0,
				.probe.procedure         = cast(void*,
								&patch_coverage_json),
			};

			fprintf(out,
				"    (instruction\n"
				"     #:mnemonic \"%s\"\n"
				"     #:operands \"%s\"\n"
				"     #:bytes #vu8(",
				dfunc->insns[k].mnemonic,
				dfunc->insns[k].op_str);

			for (size_t b=0; b<dfunc->insns[k].size; ++b) {

				if (b) {
					fputc(' ', out);
				}

				fprintf(out, "%u", dfunc->insns[k].bytes[b]);
			}

			fprintf(out, ")\n");

			switch (make_patch(k,
					   dfunc,
					   &exec_model,
					   PATCH_ABI_OS,
					   &patch)) {
			case PATCH_OK: {
#if __x86_64__
				fprintf(out,
					"     #:solution '%s",
					arch_patch_algorithm(patch));
#endif
				drop_patch(patch);
				break;
			}
			default:
				fprintf(out, "     #:solution 'none");
				break;
			}

			fputc(')', out);

			if (k + 1 == dfunc->insns_cnt) {
				fprintf(out, "))");
			}

			fputc('\n', out);
		}

		if (f + 1 == functions_count) {
			fprintf(out, "))");
		}

		++f;
	}

	return PATCH_OK;
}

__public
patch_status patch_coverage(const char *module, int out,
			    enum patch_coverage_format fmt)
{
	API_ENTRY(api_ret);
	struct dw_module *mod;
	FILE *fout;
	int fd;

	if (out < 0) {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "invalid file descriptor",
				     "#:descriptor %d", out);
		goto out;
	}

	fd = dup(out);

	if (fd < 0) {
		api_ret = push_error(PATCH_ERR_SYS,
				     "failed to dup file descriptor",
				     "#:descriptor %d #:error %s",
				     out, strerror(errno));
		goto out;
	}

	fout = fdopen(fd, "w");

	if (!fout) {
		api_ret = push_error(PATCH_ERR_SYS,
				     "failed to fdopen() file descriptor",
				     "#:file-descriptor %d",
				     fd);
		goto out;
	}

	mod = dwarf_find_module(module);

	if (NULL == mod) {
		api_ret = push_error(PATCH_ERR_INVAL,
				     "no module matching pattern",
				     "#:pattern %s", module);
		goto no_mod;
	}

	switch (fmt) {
	case PATCH_COVERAGE_JSON:
		api_ret = patch_coverage_json(mod, fout);
		break;
	case PATCH_COVERAGE_SEXP:
		api_ret = patch_coverage_sexp(mod, fout);
		break;
	default:
		api_ret = push_error(PATCH_ERR_INVAL,
				     "invalid format type",
				     "#:format %d",
				     fmt);
		break;
	}
no_mod:
	fclose(fout);
out:
	API_EXIT(api_ret);
}
