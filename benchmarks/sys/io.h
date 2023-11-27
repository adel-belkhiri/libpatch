/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef BENCHMARKS_IO_H
#define BENCHARKSS_IO_H

#include <errno.h>
#include <errno.h>
#include <limits.h>
#include <unistd.h>
#include <unistd.h>

/* Took from libguile: sys-limits.h */
#define SYS_BUFSIZE_MAX (INT_MAX >> 20 << 20)

static inline int safe_ftruncate(int fd, off_t length)
{
	int err;
again:
	err = ftruncate(fd, length);

	if (err < 0 && EINTR == errno) {
		goto again;
	}

	return err;
}

static inline ssize_t safe_write(int fd, void *buf, size_t count)
{
	ssize_t wrote;

again:
	wrote = write(fd, buf, count);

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

static inline ssize_t full_write(int fd, void *buf, size_t count)
{
	ssize_t total;
	size_t left;

	total = 0;
	left  = count;
	while (left > 0) {

		ssize_t wrote;

		wrote = safe_write(fd, buf + total, left);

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

static inline ssize_t safe_read(int fd, void *buf, size_t count)
{
	ssize_t wrote;

again:
	wrote = read(fd, buf, count);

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

static inline ssize_t full_read(int fd, void *buf, size_t count)
{
	ssize_t total;
	size_t left;

	total = 0;
	left  = count;
	while (left > 0) {

		ssize_t wrote;

		wrote = safe_read(fd, buf + total, left);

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



#endif	/* BENCHMARKS_IO_H */
