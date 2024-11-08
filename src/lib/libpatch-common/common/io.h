/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_COMMON_IO_H
#define LIBPATCH_COMMON_IO_H

extern ssize_t safe_write(int fd, void *buf, size_t count);
extern ssize_t full_write(int fd, void *buf, size_t count);

extern ssize_t safe_read(int fd, void *buf, size_t count);
extern ssize_t full_read(int fd, void *buf, size_t count);

extern int safe_ftruncate(int fd, off_t length);

#endif	/* LIBPATCH_COMMON_IO_H */
