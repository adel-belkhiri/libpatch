/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_UTILS_LIST_H
#define LIBPATCH_UTILS_LIST_H

#include <urcu/hlist.h>
#include <urcu/list.h>

static inline bool cds_hlist_empty(const struct cds_hlist_node *node)
{
	return (node->next == NULL &&
		node->prev == NULL);
}

#endif
