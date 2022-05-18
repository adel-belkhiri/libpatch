/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#define CAT_PRIMITIVE(X, Y) X ## Y
#define CAT(X, Y) CAT_PRIMITIVE(X, Y)

#define STR_PRIMITIVE(X...) #X
#define STR(X...) STR_PRIMITIVE(X)

#define MAKE_ID(PREFIX) CAT(gensym_, CAT(PREFIX, __COUNTER__))

#define WITH_CONTEXT_PRIMITIVE(VAR, IN, OUT, ARGS...) for (bool VAR=IN(ARGS); VAR; VAR=OUT(ARGS))
#define WITH_CONTEXT(ARGS...) WITH_CONTEXT_PRIMITIVE(MAKE_ID(with_context), ARGS)

/*
 * MLL = Macro logic language.
 *
 * None recursive of logic operator, because well it does not work properly.
 */
#define MLL_TRUE(X, Y)       X
#define MLL_FALSE(X, Y)      Y
#define MLL_NOT(B, ...)      B(FALSE, TRUE)
#define MLL_OR(B1, B2, ...)  B1(1, B2(1, 0))
#define MLL_AND(B1, B2, ...) B1(B2(1, 0), 0)

/*
 * The linker can goes haywire with alignement of structures placed in ELF
 * section.  This is a huge problem for iterators on such section.  Forcing
 * alignement of 8 bytes for structures on 64-bit architectures seems to solve
 * the issue.  For 32-bit architectures, the structures must be aligned to 4
 * bytes boundary instead.
 */
#if __x86_64__ || __aarch64__ || __powerpc64__ || __sparc__ || __mips__
#  define ARCH_ALIGNEMENT 8
#elif __i386__ || __arm__ || __m68k__ || __ILP32__
#  define ARCH_ALIGNEMENT 4
#endif

#define alignof(x) _Alignof(x)

#ifndef offsetof
#  define offsetof(type, member) __builtin_offsetof(type, member)
#endif

#define thread_local _Thread_local

/*
 * From the Kernel
 */
#define container_of_primitive(var, ptr, type, member)			\
	({								\
		void *var = (void *)(ptr);				\
		((type *)(var - offsetof(type, member)));		\
	})

#define container_of(ptr, type, member)					\
	container_of_primitive(MAKE_ID(container_of), ptr, type, member)

#define array_size(arr)           (sizeof(arr) / sizeof((arr)[0]))
#define field_size(x, field)      (sizeof((typeof(x)*)0)->field)
#define field_sizeof(type, field) (sizeof((type*)0)->field)
#define paddingof(A, B)           ((alignof(A) - alignof(B)) % alignof(A))
#define typecheck(X, Y)           __builtin_types_compatible_p(X, Y)
#define cast(type, value)         ((type)(value))
