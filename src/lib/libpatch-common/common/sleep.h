/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_COMMON_SLEEP_H
#define LIBPATCH_COMMON_SLEEP_H

#include <time.h>

extern void sleep_for(time_t sec, long nsec);

#endif	/* LIBPATCH_COMMON_SLEEP_H */
