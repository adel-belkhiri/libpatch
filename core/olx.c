/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include <pthread.h>

#include "core/internal.h"
#include "mem/page-allocator.h"

static pthread_key_t olx_key;

static struct allocator olx_allocator = {
	.default_prot =	PROT_READ | PROT_WRITE
};

static void drop_tls_olx(void *olx_raw)
{
	struct olx_tls_buffers *olx;

	olx = olx_raw;

	munmap(olx->write_buf, system_page_size);

	if (olx->write_buf != olx->execute_buf) {
		munmap(olx->execute_buf, system_page_size);
	}

	xfree(olx);
}

patch_err init_olx(void)
{
	patch_err ret;
	int err;

	err = pthread_key_create(&olx_key, drop_tls_olx);

	if (0 == err) {
		ret = PATCH_OK;
	} else {
		err_push("init_olx(): %s", strerror(err));
		ret = PATCH_ESYS;
	}

	return ret;
}

void fini_olx(void)
{
	pthread_key_delete(olx_key);
	allocator_drop_all(&olx_allocator);
}

struct olx_tls_buffers *get_tls_olx(void)
{
	struct olx_tls_buffers *olx;

	olx = pthread_getspecific(olx_key);

	if (unlikely(!olx)) {

		/* TODO: Embed structure in page. */
		olx = xmalloc(sizeof(*olx));

		olx->write_buf = alloc_page(ALLOC_PAGE_WXORX, 1, 0,
					    &olx->execute_buf);

		assert(MAP_FAILED != olx->write_buf);
		assert(MAP_FAILED != olx->execute_buf);

		pthread_setspecific(olx_key, olx);
	}

	return olx;
}

void init_olx_entry(struct olx_entry *entry, size_t size)
{
	entry->begin   = cast(uptr, allocator_alloc(&olx_allocator, size));
	entry->size    = size;
	entry->ref_cnt = xmalloc(sizeof(u64));

	*(entry->ref_cnt) = 1;
}

void fini_olx_entry(struct olx_entry *entry)
{
	u64 ref_cnt;

	if (!entry->ref_cnt) {
		return;
	}

	ref_cnt = *(entry->ref_cnt);

	if (1 == ref_cnt) {
		allocator_free(&olx_allocator, cast(void*, entry->begin), 0x00);
		free(entry->ref_cnt);
	} else {
		*(entry->ref_cnt) = ref_cnt - 1;
	}
}

void copy_olx_entry(struct olx_entry *entry, struct olx_entry *copy)
{
	*(entry->ref_cnt) += 1;

	memcpy(copy, entry, sizeof(struct olx_entry));
}
