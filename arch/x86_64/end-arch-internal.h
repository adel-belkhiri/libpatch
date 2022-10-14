/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_END_ARCH_INTERNAL_H
#define LIBPATCH_END_ARCH_INTERNAL_H

static inline bool is_patch_leaf(const struct patch_struct *patch)
{
	assert(patch->tp.dfunc);
	return 1 == patch->tp.dfunc->arch.is_leaf;
}

static inline bool is_patch_fentry(const struct patch_struct *patch)
{
	return patch->tp.flags & PATCH_FENTRY;
}

#endif
