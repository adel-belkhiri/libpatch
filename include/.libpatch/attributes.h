/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#if !defined(__has_attribute) || !defined(__has_builtin)
#  ifdef __GNUC__
#    include ".libpatch/compat-gcc.h"
#  else
#    error "Compiler not supported."
#  endif
#else

#if __has_attribute(__alloc_size__)
#  define __alloc_size(...) __attribute__((__alloc_size__(__VA_ARGS__)))
#else
#  define __alloc_size(...)
#endif

#if __has_attribute(__malloc__)
#  define __alloc __attribute__((__malloc__))
#  ifdef __clang__
#    define __malloc(...) __attribute__((__malloc__))
#  elif __GNUC__ < 11
#    define __malloc(...) __attribute__((__malloc__))
#  else
#    define __malloc(...) __attribute__((__malloc__, __malloc__(__VA_ARGS__)))
#  endif
#else
#  define __alloc
#  define __malloc(...)
#endif

#if __has_attribute(__alias__)
#  define __alias(...) __attribute__((__alias__(__VA_ARGS__)))
#else
#  define __alias(...)
#endif

#if __has_attribute(__always_inline__)
#  define __always_inline __attribute__((__always_inline__))
#else
#  define __always_inline
#endif

#if __has_attribute(__artificial__)
#  define __artificial __attribute__((__artificial__))
#else
#  define __artificial
#endif

#if __has_attribute(__copy__)
#  define __copy(...) __attribute__((__copy__(__VA_ARGS__)))
#else
#  define __copy(...)
#endif

#if __has_attribute(__fallthrough__)
#  define __fallthrough __attribute__((__fallthrough__))
#else
#  define __fallthrough
#endif

#if __has_attribute(__flatten__)
#  define __flatten __attribute__((__flatten__))
#else
#  define __flatten
#endif

#if __has_attribute(__constructor__)
#  define __ctor __attribute__((__constructor__))
#else
#  define __ctor
#endif

#if __has_attribute(__destructor__)
#  define __dtor __attribute__((__destructor__))
#else
#  define __dtor
#endif

#if __has_attribute(__returns_nonnull__)
#  define __return_notnull __attribute__((__returns_nonnull__))
#else
#  define __return_notnull
#endif

#if __has_attribute(__nonnull__)
#  define __notnull __attribute__((__nonnull__))
#  define __non_null(...) __attribute__((__nonnull__(__VA_VARGS__)))
#else
#  define __notnull
#  define __non_null(...)
#endif

#if __has_attribute(__noinline__)
#  define __noinline __attribute__((__noinline__))
#else
#  define __noinline
#endif

#if __has_attribute(__nonstring__)
#  define __nonstring __attribute__((__nonstring__))
#else
#  define __nonstring
#endif

#if __has_attribute(__pure__)
#  define __pure __attribute__((__pure__))
#else
#  define __pure
#endif

#if __has_attribute(__const__)
#  define __const __attribute__((__const__))
#else
#  define __const
#endif

#if __has_attribute(__format__)
#  define __format(f, n) __attribute__((__format__(f, n, n+1)))
#else
#  define __format(f, n)
#endif

#if __has_attribute(__no_profile_instrument_function__)
#  define __no_profile __attribute__((__no_profile_instrument_function__))
#else
#  define __no_profile
#endif

#if __has_attribute(__noreturn__)
#  define __noreturn __attribute__((__noreturn__))
#else
#  define __noreturn
#endif

#if __has_attribute(__warn_unused_result__)
#  define __must_check __attribute__((__warn_unused_result__))
#else
#  define __must_check
#endif

#if __has_attribute(__section__)
#  define __section(s) __attribute__((__section__(s)))
#else
#  define __section(s)
#endif

#if __has_attribute(__deprecated__)
#  define __deprecated __attribute__((__deprecated__))
#else
#  define __deprecated
#endif

#if __has_attribute(__used__)
#  define __used __attribute__((__used__))
#else
#  define __used
#endif

#if __has_attribute(__unused__)
#  define __unused __attribute__((__unused__))
#else
#  define __unused
#endif

#if __has_attribute(__packed__)
#  define __packed __attribute__((__packed__))
#else
#  warning "Missing critical attribute: packed"
#  define __packed
#endif

#if __has_attribute(__aligned__)
#  define __aligned(x) __attribute__((__aligned__(x)))
#  define __aligned_max __attribute__((__aligned__(x)))
#else
#  define __aligned(x)
#  define __aligned_max
#endif

#if __has_attribute(__weak__)
#  define __weak __attribute__((__weak__))
#else
#  define __weak
#endif

#if __has_attribute(__visibility__)
#  define __public    __attribute__((__visibility__("default")))
#  define __protected __attribute__((__visibility__("protected")))
#  define __internal  __attribute__((__visibility__("internal")))
#else
#  define __public
#  define __protected
#  define __internal
#endif

#if __has_attribute(__optnone__)
#  define __optnone __attribute__((__optnone__))
#elif __has_attribute(__optimize__)
#  define __optnone __attribute__((__optimize__("O0")))
#else
#  error "can not define __optnone"
#endif

#if __has_builtin(__builtin_expect)
#  define likely(x)   __builtin_expect(!!(x), 1)
#  define unlikely(x) __builtin_expect(!!(x), 0)
#else
#  define likely(x)   (x)
#  define unlikely(x) (x)
#endif

#endif
