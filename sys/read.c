/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2019 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * sys/read.c - read(2) wrapper
 */

#define CALL read
#include "sys/write.c"
