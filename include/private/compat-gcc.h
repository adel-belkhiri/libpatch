/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#if __GNUC__ >= 11
#  define __alloc_size(...)  __attribute__((__alloc_size__(__VA_ARGS__)))
#  define __alloc            __attribute__((__malloc__))
#  define __malloc(...)      __attribute__((__malloc__, __malloc__(__VA_ARGS__)))
#else
#  define __alloc_size(...)
#  define __alloc
#  define __malloc(...)
#endif

#if __GNUC__ >= 8
#  define __alias(...)          __attribute__((alias(__VA_ARGS__)))
#  define __always_inline       inline __attribute__((__always_inline__))
#  define __artificial          __attribute__((__artificial__))
#  define __copy(...)           __attribute__((copy(__VA_ARGS__)))
#  define __fallthrough         __attribute__((__fallthrought__))
#  define __flatten             __attribute__((__flatten__))
#  define __force
#  define __ctor                __attribute__((__constructor__))
#  define __dtor                __attribute__((__destructor__))
#  define __return_notnull      __attribute__((__returns_nonnull__))
#  define __notnull             __attribute__((__nonnull__))
#  define __non_null(...)       __attribute__((__nonnull__(__VA_ARGS__)))
#  define __noinline            __attribute__((__noinline__))
#  define __nonstring           __attribute__((__nonstring__))
#  define __pure                __attribute__((__pure__))
#  define __const               __attribute__((__const__))
#  define __format(f, n)        __attribute__((__format__(f, n, n+1)))
#  define __noreturn            __attribute__((__noreturn__))
#  define __must_check          __attribute__((__warn_unused_result__))
#  define __section(s)          __attribute__((__section__(s)))
#  define __deprecated          __attribute__((__deprecated__))
#  define __used                __attribute__((used))
#  define __unused              __attribute__((__unused__))
#  define __packed              __attribute__((__packed__))
#  define __aligned(x)          __attribute__((__aligned__(x)))
#  define __aligned_max         __attribute__((__aligned__))
#  define __no_profile          __attribute__((__no_profile_instrument_function__))
#  define likely(x)             __builtin_expect (!!(x), 1)
#  define unlikely(x)           __builtin_expect (!!(x), 0)
#  define __public              __attribute__((visibility("default")))
#  define __protected           __attribute__((visibility("protected")))
#  define __internal            __attribute__((visibility("internal")))
#  define __weak                __attribute__((__weak__))
#  define __optnone             __attribute__((__optimize__("O0")))
#else
#  define __alias(...)
#  define __always_inline
#  define __artificial
#  define __copy(...)
#  define __fallthrough
#  define __flatten
#  define __force
#  define __ctor
#  define __dtor
#  define __return_notnull
#  define __notnull
#  define __non_null(...)
#  define __noinline
#  define __nonstring
#  define __pure
#  define __const
#  define __format(f, n)
#  define __noreturn
#  define __must_check
#  define __section(s)
#  define __deprecated
#  define __used
#  define __unused
#  define __packed
#  define __aligned(x)
#  define __aligned_max
#  define likely(x)   (x)
#  define unlikely(x) (x)
#  define __public
#  define __protected
#  define __internal
#  define __weak
#endif	/* __GNUC__ */
