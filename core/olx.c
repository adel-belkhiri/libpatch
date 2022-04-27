/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include <pthread.h>

#include "core/internal.h"

static pthread_key_t olx_key;

static struct allocator olx_allocator = {
	.default_prot =	PROT_READ | PROT_WRITE
};

static void drop_local_olx(void *olx)
{
	munmap(olx, system_page_size);
}

patch_err init_olx(void)
{
	patch_err ret;
	int err;

	err = pthread_key_create(&olx_key, drop_local_olx);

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

void *get_tls_olx(void)
{
	void *olx;

	olx = pthread_getspecific(olx_key);

	if (unlikely(!olx)) {
		/* FIXME: W^X */
		olx = mmap(NULL, system_page_size, PROT_READ | PROT_WRITE | PROT_EXEC,
			   MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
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
