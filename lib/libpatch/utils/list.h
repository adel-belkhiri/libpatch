/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_UTILS_LIST_H
#define LIBPATCH_UTILS_LIST_H

#include <urcu/hlist.h>
#include <urcu/list.h>
#include <urcu/rcuhlist.h>

static inline bool cds_hlist_head_empty(const struct cds_hlist_head *head)
{
	return (head->next == NULL);
}

static inline bool cds_hlist_empty(const struct cds_hlist_node *node)
{
	return (node->next == NULL &&
		node->prev == NULL);
}

static inline void cds_hlist_init(struct cds_hlist_node *node)
{
	node->next = node->prev = NULL;
}

static inline void cds_hlist_del_and_init(struct cds_hlist_node *node)
{
	cds_hlist_del(node);
	cds_hlist_init(node);
}

#endif
