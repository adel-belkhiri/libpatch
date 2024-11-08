/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#if __GNUC__ >= 11
#  define cattr_alloc_size(...)  __attribute__((__alloc_size__(__VA_ARGS__)))
#  define cattr_alloc            __attribute__((__malloc__))
#  define cattr_malloc(...)      __attribute__((__malloc__, __malloc__(__VA_ARGS__)))
#else
#  define cattr_alloc_size(...)
#  define cattr_alloc
#  define cattr_malloc(...)
#endif

#if __GNUC__ >= 8
#  define cattr_alias(...)          __attribute__((alias(__VA_ARGS__)))
#  define cattr_always_inline       inline __attribute__((__always_inline__))
#  define cattr_artificial          __attribute__((__artificial__))
#  define cattr_copy(...)           __attribute__((copy(__VA_ARGS__)))
#  define cattr_fallthrough         __attribute__((__fallthrought__))
#  define cattr_flatten             __attribute__((__flatten__))
#  define cattr_force
#  define cattr_ctor                __attribute__((__constructor__))
#  define cattr_dtor                __attribute__((__destructor__))
#  define cattr_return_notnull      __attribute__((__returns_nonnull__))
#  define cattr_notnull             __attribute__((__nonnull__))
#  define cattr_non_null(...)       __attribute__((__nonnull__(__VA_ARGS__)))
#  define cattr_noinline            __attribute__((__noinline__))
#  define cattr_nonstring           __attribute__((__nonstring__))
#  define cattr_pure                __attribute__((__pure__))
#  define cattr_const               __attribute__((__const__))
#  define cattr_format(f, n)        __attribute__((__format__(f, n, n+1)))
#  define cattr_noreturn            __attribute__((__noreturn__))
#  define cattr_must_check          __attribute__((__warn_unused_result__))
#  define cattr_section(s)          __attribute__((__section__(s)))
#  define cattr_deprecated          __attribute__((__deprecated__))
#  define cattr_used                __attribute__((used))
#  define cattr_unused              __attribute__((__unused__))
#  define cattr_packed              __attribute__((__packed__))
#  define cattr_aligned(x)          __attribute__((__aligned__(x)))
#  define cattr_aligned_max         __attribute__((__aligned__))
#  define cattr_no_profile          __attribute__((__no_profile_instrument_function__))
#  define likely(x)             __builtin_expect (!!(x), 1)
#  define unlikely(x)           __builtin_expect (!!(x), 0)
#  define cattr_public              __attribute__((visibility("default")))
#  define cattr_protected           __attribute__((visibility("protected")))
#  define cattr_internal            __attribute__((visibility("internal")))
#  define cattr_weak                __attribute__((__weak__))
#  define cattr_optnone             __attribute__((__optimize__("O0")))
#else
#  define cattr_alias(...)
#  define cattr_always_inline
#  define cattr_artificial
#  define cattr_copy(...)
#  define cattr_fallthrough
#  define cattr_flatten
#  define cattr_force
#  define cattr_ctor
#  define cattr_dtor
#  define cattr_return_notnull
#  define cattr_notnull
#  define cattr_non_null(...)
#  define cattr_noinline
#  define cattr_nonstring
#  define cattr_pure
#  define cattr_const
#  define cattr_format(f, n)
#  define cattr_noreturn
#  define cattr_must_check
#  define cattr_section(s)
#  define cattr_deprecated
#  define cattr_used
#  define cattr_unused
#  define cattr_packed
#  define cattr_aligned(x)
#  define cattr_aligned_max
#  define likely(x)   (x)
#  define unlikely(x) (x)
#  define cattr_public
#  define cattr_protected
#  define cattr_internal
#  define cattr_weak
#endif	/* __GNUC__ */
