/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include "utils/page.h"

int make_region_rwx(uptr start, size_t size)
{
	void *page, *next_page;

	page      = align_to_page(start);
	next_page = align_to_page(start + size);

	return mprotect(page, system_page_size * (1 + (next_page - page) / system_page_size),
			PROT_READ | PROT_WRITE | PROT_EXEC);
}
