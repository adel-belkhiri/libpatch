/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2019 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * sys/write.c - write(2) wrapper
 */

#include <errno.h>
#include <limits.h>
#include <unistd.h>

#include "sys/io.h"

/* Took from libguile: sys-limits.h */
#define SYS_BUFSIZE_MAX (INT_MAX >> 20 << 20)

#ifndef CALL
#  define CALL write
#endif

ssize_t CAT(safe_, CALL)(int fd, void *buf, size_t count)
{
	ssize_t wrote;

again:
	wrote = CALL(fd, buf, count);

	if (wrote < 0) {
		if (EINTR == errno) {
			goto again;
		} else if (EINVAL == errno && SYS_BUFSIZE_MAX < count) {
			count = SYS_BUFSIZE_MAX;
			goto again;
		}
 	}

	return wrote;
}

ssize_t CAT(full_, CALL)(int fd, void *buf, size_t count)
{
	ssize_t total;
	size_t left;

	total = 0;
	left  = count;
	while (left > 0) {

		ssize_t wrote;

		wrote = CAT(safe_, CALL)(fd, buf + total, left);

		if (wrote < 0) {
			return wrote;
		}

		if (wrote == 0) {
			break;
		}

		total += wrote;
		left  -= wrote;
	}

	return total;
}
