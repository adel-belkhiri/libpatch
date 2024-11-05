/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_MEM_PAGE_ALLOCATOR_H
#define LIBPATCH_MEM_PAGE_ALLOCATOR_H

#define ALLOC_PAGE_FIXED  (1u << 0x0)
#define ALLOC_PAGE_WXORX  (1u << 0x1)
#define ALLOC_PAGE_HIJACK (1u << 0x2)

extern void *alloc_page(const char *name, uint flags, size_t page_cnt, uptr at, void **execute_only);

#endif
