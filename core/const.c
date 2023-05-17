/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <unistd.h>

#include <libpatch/patch.h>

#include "core/const.h"
#include "core/last-error.h"

size_t system_page_size = 0;
size_t instruction_cache_line_size = 0;
size_t data_cache_line_size = 0;
size_t instruction_cache_line_per_page = 0;
size_t data_cache_line_per_page = 0;

static inline void set_const(size_t *c, int name)
{
	long value = sysconf(name);

	if (-1 != value) {
		*c = cast(size_t, value);
	}
}

patch_status init_const(void)
{
	set_const(&system_page_size, _SC_PAGESIZE);

	if (!get_cache_line_sizes_arch(&data_cache_line_size,
				       &instruction_cache_line_size)) {
		return push_error(PATCH_ERR_SYS,
				  "could not determine cache line sizes",
				  NULL);
	}

	assert_pow2(system_page_size);
	assert_pow2(data_cache_line_size);
	assert_pow2(instruction_cache_line_size);

	data_cache_line_per_page = (system_page_size /
				    data_cache_line_size);

	instruction_cache_line_per_page = (system_page_size /
					   instruction_cache_line_size);

	return PATCH_OK;
}

void dump_const(FILE *fp)
{
	fprintf(fp,
		"core/const:\n"
		"\t#:system-page-size                %zu\n"
		"\t#:instruction-cache-line-size     %zu\n"
		"\t#:instruction-cache-line-per-page %zu\n"
		"\t#:data-cache-line-size            %zu\n"
		"\t#:data-cache-line-per-page        %zu\n"
		"\n",
		system_page_size,
		instruction_cache_line_size,
		instruction_cache_line_per_page,
		data_cache_line_size,
		data_cache_line_per_page);

}
