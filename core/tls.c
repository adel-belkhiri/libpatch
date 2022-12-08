/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <pthread.h>

#include "core/internal.h"
#include "mem/page-allocator.h"
#include "utils/buf.h"

static pthread_key_t tls_infos_key;

/*
 * FIXME: Should we also free coroutines?  Is it a bug from the runtime if not
 * all coroutines from a user thread are freed?
 */
static void drop_tls_infos(void *olx_raw)
{
	struct tls_infos *olx;

	olx = olx_raw;

	buf_del(olx->default_ret_stack);

	xfree(olx);
}


static struct tls_infos *make_tls_infos(void)
{
	struct tls_infos *infos;
	size_t size;

	size = sizeof(*infos);

	size += pow2_padding(size, cache_l1_size);

	infos = xmemalign(cache_l1_size, size);

	buf_new(infos->default_ret_stack);

	infos->current_ret_stack = infos->default_ret_stack;

	CDS_INIT_LIST_HEAD(&infos->coroutines);

	return infos;
}

struct tls_infos *get_tls_infos(void)
{
	struct tls_infos *infos;

	infos = pthread_getspecific(tls_infos_key);

	if (unlikely(!infos)) {

		infos = make_tls_infos();

		pthread_setspecific(tls_infos_key, infos);
	}

	return infos;
}

patch_err init_tls(void)
{
	patch_err ret;
	int err;

	err = pthread_key_create(&tls_infos_key, drop_tls_infos);

	if (0 == err) {
		ret = PATCH_OK;
	} else {
		tracef("init_tls(): %s", strerror(err));
		ret = PATCH_ESYS;
	}

	return ret;
}

void fini_tls(void)
{
	pthread_key_delete(tls_infos_key);
}
