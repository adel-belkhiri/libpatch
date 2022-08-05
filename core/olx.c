/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <sys/mman.h>

#include <pthread.h>

#include "core/internal.h"
#include "mem/page-allocator.h"
#include "utils/buf.h"

static pthread_key_t olx_key;

static void drop_tls_olx(void *olx_raw)
{
	struct olx_tls_buffers *olx;

	olx = olx_raw;

	munmap(olx->write_buf, system_page_size);

	if (olx->write_buf != olx->execute_buf) {
		munmap(olx->execute_buf, system_page_size);
	}

	buf_del(olx->ret_stack);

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
}

struct olx_tls_buffers *get_tls_olx(void)
{
	struct olx_tls_buffers *olx;
	int saved_errno;

	saved_errno = errno;

	olx = pthread_getspecific(olx_key);

	if (unlikely(!olx)) {

		rseq_register_current_thread();

		/* TODO: Embed structure in page. */
		olx = xmalloc(sizeof(*olx));

		olx->write_buf = alloc_page("tls-olx",
					    ALLOC_PAGE_WXORX, 1, 0,
					    &olx->execute_buf);

		buf_new(olx->ret_stack);

		assert(MAP_FAILED != olx->write_buf);
		assert(MAP_FAILED != olx->execute_buf);

		olx->user_tls = NULL;

		pthread_setspecific(olx_key, olx);
	}

	errno = saved_errno;

	return olx;
}
