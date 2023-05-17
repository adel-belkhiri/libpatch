/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <errno.h>

#include <pthread.h>

#include "core/last-error.h"
#include "core/tls.h"
#include "mem/alloc.h"
#include "mem/page-allocator.h"
#include "utils/list.h"

static pthread_key_t tls_infos_key;
static pthread_mutex_t tls_infos_list_mutex = PTHREAD_MUTEX_INITIALIZER;
static CDS_LIST_HEAD(tls_infos_list);

static void drop_tls_infos(struct tls_infos *infos)
{
	struct stack *stack, *tmp;

	/* Unregister this thread. */
	pthread_mutex_lock(&tls_infos_list_mutex);
	cds_list_del(&infos->node);
	pthread_mutex_unlock(&tls_infos_list_mutex);

	/*
	 * We're dropping the return stack of a thread.
	 *
	 * Since a thread may have stacks, we also need to drop these.
	 *
	 * However, the current return stack is not synchronize with `pcurrent'
	 * until a switch is made.  In order words, we need to compare the
	 * return stack of the stacks and the thread stack to determine if
	 * its the current stack.  If so, we do not need to free it, since it's
	 * possible that it has been already reallocated when pushing on the
	 * current stack.
	 *
	 * This is necessary to avoid double free corruption.
	 */
	pthread_mutex_lock(&infos->stacks_mutex);
	cds_list_for_each_entry_safe(stack, tmp, &infos->stacks, node) {
		cds_list_del(&stack->node);
		if (infos->pcurrent != &stack->ret_stack) {
			drop_ret_infos(stack->ret_stack.infos,
				       stack->ret_stack.len);
		}
		xfree(stack);
	}
	pthread_mutex_unlock(&infos->stacks_mutex);

	if (infos->pcurrent != &(infos->default_ret_stack)) {
		drop_ret_infos(infos->default_ret_stack.infos,
			       infos->default_ret_stack.len);
	}

	drop_ret_infos(infos->current_ret_stack.infos,
		       infos->current_ret_stack.len);

	if (unlikely(pthread_mutex_destroy(&infos->stacks_mutex))) {
		panic("pthread_mutex_destroy() - %m");
	}

	munmap(infos, system_page_size);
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
	infos->default_ret_stack.infos = make_ret_infos(16);

	infos->pcurrent = &infos->default_ret_stack;
	infos->current_ret_stack = *(infos->pcurrent);

	if (unlikely(pthread_mutex_init(&infos->stacks_mutex, NULL))) {
		panic("pthread_mutex_init() - %m");
	}

	CDS_INIT_LIST_HEAD(&infos->stacks);
	CDS_INIT_LIST_HEAD(&infos->node);

	pthread_setspecific(tls_infos_key, infos);

	/* Register this thread. */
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

static void drop_tls_infos_when_thread_dies(void *infos)
{
	drop_tls_infos(infos);
}

patch_status init_tls(void)
{
	patch_status ret = PATCH_BUG;
	int err;

	err = pthread_key_create(&tls_infos_key,
				 drop_tls_infos_when_thread_dies);

	assert(cds_list_empty(&tls_infos_list));

	if (0 == err) {
		ret = PATCH_OK;
	} else {
		ret = push_error(PATCH_ERR_SYS,
				 "failed to create pthread key",
				 "#:error %s",
				 strerror(errno));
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
		drop_tls_infos(infos);
	}
}

static void do_migrate_stack(struct stack *stack, struct tls_infos *infos)
{
	pthread_mutex_lock(&infos->stacks_mutex);
	cds_list_add(&stack->node, &infos->stacks);
	pthread_mutex_unlock(&infos->stacks_mutex);
}

bool migrate_stack(struct stack *stack, struct tls_infos *infos)
{
	bool success;
	struct tls_infos *it;

	/*
	 * At this point, we need to ensure that the tls_infos is still valid
	 * during the switch.  The only way is to iterate over the set of
	 * registered thread and compare pointers.
	 */
	pthread_mutex_lock(&tls_infos_list_mutex);

	cds_list_for_each_entry(it, &tls_infos_list, node) {
		if (it == infos) {
			success = true;
			do_migrate_stack(stack, infos);
			goto out;
		}
	}

	success = false;
out:
	pthread_mutex_unlock(&tls_infos_list_mutex);

	return success;
}
