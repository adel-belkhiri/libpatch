/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <string.h>

static inline bool streq(const char *A, const char *B)
{
	return 0 == strcmp(A, B);
}
