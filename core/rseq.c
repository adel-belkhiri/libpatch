/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include "core/internal.h"

patch_err init_rseq(void)
{
	return rseq_available() == 1 ? PATCH_OK : PATCH_ESYS;
}

void fini_rseq(void)
{
	/* NO OP */
}
