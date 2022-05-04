/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_CORE_RSEQ_H
#define LIBPATCH_CORE_RSEQ_H

#include <rseq/rseq.h>

#include "libpatch/patch.h"

extern patch_err init_rseq(void);
extern void fini_rseq(void);

#endif
