/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2019 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * utils/io.c - I/O wrappers
 */

#include <errno.h>
#include <unistd.h>

#include "utils/io.h"

int safe_ftruncate(int fd, off_t length)
{
	int err;
again:
	err = ftruncate(fd, length);

	if (err < 0 && EINTR == errno) {
		goto again;
	}

	return err;
}
