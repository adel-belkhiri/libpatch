/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#if !defined(__cplusplus)
#  define static_assert(...) _Static_assert(__VA_ARGS__)
#endif

#ifdef DEBUG
#  define assert(COND...)						\
	if (unlikely(!(COND))) panic("Failed assertion: `" #COND "`")
#else
#  define assert(...) do { } while(0)
#endif

#define PRE_CONDITION(COND...) assert(COND)

static inline bool is_aligned_to(const void *const ptr, unsigned long align)
{
	return 0 == ((unsigned long)ptr % align);
}

cattr_pure
static inline bool assert_align(void *ptr, unsigned long align)
{
	(void)ptr;
	(void)align;

	assert(is_aligned_to(ptr, align));

	return true;
}
#define assert_align(PTR) assert_align(PTR, _Alignof(typeof(*PTR)))

#define static_assert_type_align(type, alignement)			\
	static_assert(alignement == _Alignof(type), "Bad alignment of type")

static inline bool assert_pow2(unsigned long N)
{
	(void)N;

	assert(N && !(N & (N - 1)));

	return true;
}

#define static_assert_pow2(N)					\
	static_assert(N && !(N & (N - 1)), "Not a power of 2")


static inline bool assert_signed_distance(uptr a cattr_unused,
					  uptr b cattr_unused,
					  ptrdiff_t d1 cattr_unused,
					  ptrdiff_t d2 cattr_unused)
{
	ptrdiff_t d cattr_unused = a - b;

	assert(d1 <= d);
	assert(d < d2);

	return true;
}
