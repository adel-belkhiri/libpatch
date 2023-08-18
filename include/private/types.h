/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef size_t  usize;
typedef ssize_t isize;

typedef uint8_t   u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef int8_t   s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

typedef uintptr_t uptr;

typedef float  f32;
typedef double f64;

typedef unsigned char        uchar;
typedef unsigned int         uint;
typedef unsigned long int    ulong;

#ifndef NULL
#  define NULL ((void*)0)
#endif
