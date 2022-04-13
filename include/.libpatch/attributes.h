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
#  pragma message "No __alloc_size__ attribute."
#endif

#if __has_attribute(__malloc__)
#  define __alloc __attribute__((__malloc__))
#  ifdef __clang__
#    define __malloc(...) __attribute__((__malloc__))
#  else
#    define __malloc(...) __attribute__((__malloc__, __malloc__(__VA_ARGS__)))
#  endif
#else
#  define __alloc
#  define __malloc(...)
#  pragma message "No __malloc__ attribute."
#endif

#if __has_attribute(__alias__)
#  define __alias(...) __attribute__((__alias__(__VA_ARGS__)))
#else
#  define __alias(...)
#  pragma message "No __alias__ attribute."
#endif

#if __has_attribute(__always_inline__)
#  define __always_inline __attribute__((__always_inline__))
#else
#  define __always_inline
#  pragma message "No __always_inline__ attribute."
#endif

#if __has_attribute(__artificial__)
#  define __artificial __attribute__((__artificial__))
#else
#  define __artificial
#  pragma message "No __artificial__ attribute."
#endif

#if __has_attribute(__copy__)
#  define __copy(...) __attribute__((__copy__(__VA_ARGS__)))
#else
#  define __copy(...)
#  pragma message "No __copy__ attribute."
#endif

#if __has_attribute(__fallthrough__)
#  define __fallthrough __attribute__((__fallthrough__))
#else
#  define __fallthrough
#  pragma message "No __fallthrough__ attribute."
#endif

#if __has_attribute(__flatten__)
#  define __flatten __attribute__((__flatten__))
#else
#  define __flatten
#  pragma message "No __flatten__ attribute."
#endif

#if __has_attribute(__constructor__)
#  define __ctor __attribute__((__constructor__))
#else
#  define __ctor
#  pragma message "No __constructor__ attribute."
#endif

#if __has_attribute(__destructor__)
#  define __dtor __attribute__((__destructor__))
#else
#  define __dtor
#  pragma message "No __destructor__ attribute."
#endif

#if __has_attribute(__returns_nonnull__)
#  define __return_notnull __attribute__((__returns_nonnull__))
#else
#  define __return_notnull
#  pragma message "No __returns_nonnull__ attribute."
#endif

#if __has_attribute(__nonnull__)
#  define __notnull __attribute__((__nonnull__))
#  define __non_null(...) __attribute__((__nonnull__(__VA_VARGS__)))
#else
#  define __notnull
#  define __non_null(...)
#  pragma message "No __nonnull__ attribute."
#endif

#if __has_attribute(__noinline__)
#  define __noinline __attribute__((__noinline__))
#else
#  define __noinline
#  pragma message "No __noinline__ attribute."
#endif

#if __has_attribute(__nonstring__)
#  define __nonstring __attribute__((__nonstring__))
#else
#  define __nonstring
#  pragma message "No __nonstring__ attribute."
#endif

#if __has_attribute(__pure__)
#  define __pure __attribute__((__pure__))
#else
#  define __pure
#  pragma message "No __pure__ attribute."
#endif

#if __has_attribute(__const__)
#  define __const __attribute__((__const__))
#else
#  define __const
#  pragma message "No __const__ attribute."
#endif

#if __has_attribute(__format__)
#  define __format(f, n) __attribute__((__format__(f, n, n+1)))
#else
#  define __format(f, n)
#  pragma message "No __format__ attribute."
#endif

#if __has_attribute(__noreturn__)
#  define __noreturn __attribute__((__noreturn__))
#else
#  define __noreturn
#  pragma message "No __noreturn__ attribute."
#endif

#if __has_attribute(__warn_unused_result__)
#  define __must_check __attribute__((__warn_unused_result__))
#else
#  define __must_check
#  pragma message "No __warn_unused_result__ attribute."
#endif

#if __has_attribute(__section__)
#  define __section(s) __attribute__((__section__(s)))
#else
#  define __section(s)
#  pragma message "No __section__ attribute."
#endif

#if __has_attribute(__deprecated__)
#  define __deprecated __attribute__((__deprecated__))
#else
#  define __deprecated
#  pragma message "No __deprecated__ attribute."
#endif

#if __has_attribute(__used__)
#  define __used __attribute__((__used__))
#else
#  define __used
#  pragma message "No __used__ attribute."
#endif

#if __has_attribute(__packed__)
#  define __packed __attribute__((__packed__))
#else
#  define __packed
#  pragma message "No __packed__ attribute."
#endif

#if __has_attribute(__aligned__)
#  define __aligned(x) __attribute__((__aligned__(x)))
#  define __aligned_max __attribute__((__aligned__(x)))
#else
#  define __aligned(x)
#  define __aligned_max
#  pragma message "No __aligned__ attribute."
#endif

#if __has_attribute(__weak__)
#  define __weak __attribute__((__weak__))
#else
#  define __weak
#  pragma message "No __weak__ attribute."
#endif

#if __has_attribute(__visibility__)
#  define __public    __attribute__((__visibility__("default")))
#  define __protected __attribute__((__visibility__("protected")))
#  define __internal  __attribute__((__visibility__("internal")))
#else
#  define __public
#  define __protected
#  define __internal
#  pragma message "No __visibility__ attribute."
#endif

#if __has_builtin(__builtin_expect)
#  define likely(x)   __builtin_expect(!!(x), 1)
#  define unlikely(x) __builtin_expect(!!(x), 0)
#else
#  define likely(x)   (x)
#  define unlikely(x) (x)
#  pragma message "No __builtin_expect builtin."
#endif

#endif
