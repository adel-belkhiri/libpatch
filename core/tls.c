/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <pthread.h>

#include "core/internal.h"
#include "mem/page-allocator.h"
#include "utils/list.h"

static pthread_key_t tls_infos_key;
static pthread_mutex_t tls_infos_list_mutex = PTHREAD_MUTEX_INITIALIZER;
static CDS_LIST_HEAD(tls_infos_list);

static void drop_tls_infos(struct tls_infos *infos, bool protect_list)
{
	struct coroutine *co, *tmp;

	/*
	 * We're dropping the return stack of a thread.
	 *
	 * Since a thread may have coroutines, we also need to drop these.
	 *
	 * However, the current return stack is not synchronize with `pcurrent'
	 * until a switch is made.  In order words, we need to compare the
	 * return stack of the coroutines and the thread stack to determine if
	 * its the current stack.  If so, we do not need to free it, since it's
	 * possible that it has been already reallocated when pushing on the
	 * current stack.
	 *
	 * This is necessary to avoid double free corruption.
	 */
	cds_list_for_each_entry_safe(co, tmp, &infos->coroutines, node) {
		cds_list_del(&co->node);
		if (infos->pcurrent != &co->ret_stack) {
			drop_ret_infos(co->ret_stack.infos,
				       co->ret_stack.len);
		}

		xfree(co);
	}

	if (protect_list) {
		pthread_mutex_lock(&tls_infos_list_mutex);
		cds_list_del(&infos->node);
		pthread_mutex_unlock(&tls_infos_list_mutex);
	} else {
		cds_list_del(&infos->node);
	}

	if (infos->pcurrent != &(infos->default_ret_stack)) {
		drop_ret_infos(infos->default_ret_stack.infos,
			       infos->default_ret_stack.len);
	}

	drop_ret_infos(infos->current_ret_stack.infos,
		       infos->current_ret_stack.len);

	munmap(infos, system_page_size);
}

static void drop_tls_infos_when_thread_die(void *infos_raw)
{
	drop_tls_infos(infos_raw, true);
}

static struct tls_infos *make_tls_infos(void)
{
	struct tls_infos *infos;
	size_t size;

	size = sizeof(*infos);

	size += pow2_padding(size, system_page_size);

	infos = mmap(NULL, size,
		     PROT_READ | PROT_WRITE,
		     MAP_ANONYMOUS | MAP_PRIVATE,
		     -1, 0);

	infos->default_ret_stack.cnt   = 0;
	infos->default_ret_stack.len   = 16;
	infos->default_ret_stack.infos = make_ret_infos(infos->default_ret_stack.len);

	infos->pcurrent = &infos->default_ret_stack;
	infos->current_ret_stack = *(infos->pcurrent);

	CDS_INIT_LIST_HEAD(&infos->coroutines);
	CDS_INIT_LIST_HEAD(&infos->node);

	pthread_setspecific(tls_infos_key, infos);

	pthread_mutex_lock(&tls_infos_list_mutex);
	cds_list_add(&infos->node, &tls_infos_list);
	pthread_mutex_unlock(&tls_infos_list_mutex);

	return infos;
}

static __thread struct tls_infos *tls_infos = NULL;

struct tls_infos *get_tls_infos(void)
{
	struct tls_infos *infos;

	infos = tls_infos;

	if (unlikely(NULL == infos)) {
		tls_infos = infos = make_tls_infos();
	}

	return infos;
}

patch_err init_tls(void)
{
	patch_err ret;
	int err;

	err = pthread_key_create(&tls_infos_key,
				 drop_tls_infos_when_thread_die);

	assert(cds_list_empty(&tls_infos_list));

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
	struct tls_infos *infos, *tmp;

	pthread_key_delete(tls_infos_key);

	/* Coupled with thread fence in core/tls.h */
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	cds_list_for_each_entry_safe(infos, tmp, &tls_infos_list, node) {
		drop_tls_infos(infos, false);
	}
}
