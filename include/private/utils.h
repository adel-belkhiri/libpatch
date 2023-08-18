/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

static inline uint64_t pow2_padding(uint64_t x, uint64_t p)
{
	assert_pow2(p);
	return (p - (x & (p - 1u))) & (p - 1u);
}

static inline uint64_t fast_modpow2(uint64_t x, uint64_t p)
{
	assert_pow2(p);
	return x & (p - 1u);
}
