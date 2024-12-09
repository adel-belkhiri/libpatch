/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#ifndef LIBPATCH_COMPAT_H
#define LIBPATCH_COMPAT_H

/* Taken from LTTng-UST */
#ifdef __cplusplus
#  define libpatch_static_assert(predicate, msg, c_identifier_msg)  \
	static_assert(predicate, msg)
#elif defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
#  define libpatch_static_assert(predicate, msg, c_identifier_msg)  \
	_Static_assert(predicate, msg)
#else
#  define libpatch_static_assert(predicate, msg, c_identifier_msg)  \
	void libpatch_static_assert_proto(char c_identifier_msg[2*!!(predicate)-1])
#endif

#endif	/* LIBPATCH_COMPAT_H */
