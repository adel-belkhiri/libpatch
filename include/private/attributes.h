/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#if !defined(__has_attribute) || !defined(__has_builtin)
#  ifdef __GNUC__
#    include "private/compat-gcc.h"
#  else
#    error "Compiler not supported."
#  endif
#else

#if __has_attribute(__alloc_size__)
#  define cattr_alloc_size(...) __attribute__((__alloc_size__(__VA_ARGS__)))
#else
#  define cattr_alloc_size(...)
#endif

#if __has_attribute(__malloc__)
#  define cattr_alloc __attribute__((__malloc__))
#  ifdef __clang__
#    define cattr_malloc(...) __attribute__((__malloc__))
#  elif __GNUC__ < 11
#    define cattr_malloc(...) __attribute__((__malloc__))
#  else
#    define cattr_malloc(...) __attribute__((__malloc__, __malloc__(__VA_ARGS__)))
#  endif
#else
#  define cattr_alloc
#  define cattr_malloc(...)
#endif

#if __has_attribute(__alias__)
#  define cattr_alias(...) __attribute__((__alias__(__VA_ARGS__)))
#else
#  define cattr_alias(...)
#endif

#if __has_attribute(__always_inline__)
#  define cattr_always_inline __attribute__((__always_inline__))
#else
#  define cattr_always_inline
#endif

#if __has_attribute(__artificial__)
#  define cattr_artificial __attribute__((__artificial__))
#else
#  define cattr_artificial
#endif

#if __has_attribute(__copy__)
#  define cattr_copy(...) __attribute__((__copy__(__VA_ARGS__)))
#else
#  define cattr_copy(...)
#endif

#if __has_attribute(__fallthrough__)
#  define cattr_fallthrough __attribute__((__fallthrough__))
#else
#  define cattr_fallthrough
#endif

#if __has_attribute(__flatten__)
#  define cattr_flatten __attribute__((__flatten__))
#else
#  define cattr_flatten
#endif

#if __has_attribute(__constructor__)
#  define cattr_ctor __attribute__((__constructor__))
#else
#  define cattr_ctor
#endif

#if __has_attribute(__destructor__)
#  define cattr_dtor __attribute__((__destructor__))
#else
#  define cattr_dtor
#endif

#if __has_attribute(__returns_nonnull__)
#  define cattr_return_notnull __attribute__((__returns_nonnull__))
#else
#  define cattr_return_notnull
#endif

#if __has_attribute(__nonnull__)
#  define cattr_notnull __attribute__((__nonnull__))
#  define cattr_non_null(...) __attribute__((__nonnull__(__VA_ARGS__)))
#else
#  define cattr_notnull
#  define cattr_non_null(...)
#endif

#if __has_attribute(__noinline__)
#  define cattr_noinline __attribute__((__noinline__))
#else
#  define cattr_noinline
#endif

#if __has_attribute(__nonstring__)
#  define cattr_nonstring __attribute__((__nonstring__))
#else
#  define cattr_nonstring
#endif

#if __has_attribute(__pure__)
#  define cattr_pure __attribute__((__pure__))
#else
#  define cattr_pure
#endif

#if __has_attribute(__const__)
#  define cattr_const __attribute__((__const__))
#else
#  define cattr_const
#endif

#if __has_attribute(__format__)
#  define cattr_format(f, n) __attribute__((__format__(f, n, n+1)))
#else
#  define cattr_format(f, n)
#endif

#if __has_attribute(__no_profile_instrument_function__)
#  define cattr_no_profile __attribute__((__no_profile_instrument_function__))
#else
#  define cattr_no_profile
#endif

#if __has_attribute(__noreturn__)
#  define cattr_noreturn __attribute__((__noreturn__))
#else
#  define cattr_noreturn
#endif

#if __has_attribute(__warn_unused_result__)
#  define cattr_must_check __attribute__((__warn_unused_result__))
#else
#  define cattr_must_check
#endif

#if __has_attribute(__section__)
#  define cattr_section(s) __attribute__((__section__(s)))
#else
#  define cattr_section(s)
#endif

#if __has_attribute(__deprecated__)
#  define cattr_deprecated __attribute__((__deprecated__))
#else
#  define cattr_deprecated
#endif

#if __has_attribute(__used__)
#  define cattr_used __attribute__((__used__))
#else
#  define cattr_used
#endif

#if __has_attribute(__unused__)
#  define cattr_unused __attribute__((__unused__))
#else
#  define cattr_unused
#endif

#if __has_attribute(__packed__)
#  define cattr_packed __attribute__((__packed__))
#else
#  warning "Missing critical attribute: packed"
#  define cattr_packed
#endif

#if __has_attribute(__aligned__)
#  define cattr_aligned(x) __attribute__((__aligned__(x)))
#  define cattr_aligned_max __attribute__((__aligned__(x)))
#else
#  define cattr_aligned(x)
#  define cattr_aligned_max
#endif

#if __has_attribute(__weak__)
#  define cattr_weak __attribute__((__weak__))
#else
#  define cattr_weak
#endif

#if __has_attribute(__visibility__)
#  define cattr_public    __attribute__((__visibility__("default")))
#  define cattr_protected __attribute__((__visibility__("protected")))
#  define cattr_internal  __attribute__((__visibility__("internal")))
#else
#  define cattr_public
#  define cattr_protected
#  define cattr_internal
#endif

#if __has_attribute(__optnone__)
#  define cattr_optnone __attribute__((__optnone__))
#elif __has_attribute(__optimize__)
#  define cattr_optnone __attribute__((__optimize__("O0")))
#else
#  error "can not define cattr_optnone"
#endif

#if __has_builtin(__builtin_expect)
#  define likely(x)   __builtin_expect(!!(x), 1)
#  define unlikely(x) __builtin_expect(!!(x), 0)
#else
#  define likely(x)   (x)
#  define unlikely(x) (x)
#endif

#endif
