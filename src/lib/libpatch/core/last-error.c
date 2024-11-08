/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (C) 2023 Olivier Dion <odion@efficios.com>
 *
 * last-error.c - patch_last_error(3) implementation and internal
 * utilities.
 */

#include <stdarg.h>
#include <stdio.h>

#include <libpatch/patch.h>

#include "core/last-error.h"
#include "utils/alloc.h"

static __thread struct patch_error *last_error = NULL;

cattr_public
patch_status patch_last_error(struct patch_error *error)
{
	if (likely(last_error)) {
		if (error) {
			*error = *last_error;
		}

		return last_error->code;
	}

	if (error) {
		*error = (struct patch_error){
			.code = PATCH_OK
		};
	}

	return PATCH_OK;
}

static struct patch_error *make_error(enum patch_status code,
				      const char *origin,
				      const char *message,
				      const char *irritant_fmt,
				      va_list ap)

{
	struct patch_error *error;

	error = xmalloc(sizeof(*error));

	/*
	 * Origin and message are always constant strings.
	 */
	error->code    = code;
	error->origin  = origin;
	error->message = message;

	if (irritant_fmt) {

		va_list cp;
		char *irritant;
		int n;
		size_t size;

		irritant = NULL;
		size     = 0;

		va_copy(cp, ap);

		n = vsnprintf(irritant, size, irritant_fmt, ap);

		if (n < 0) {
			irritant = NULL;
		} else {
			size = n + 1;
			irritant = xmalloc(size);
			vsnprintf(irritant, size, irritant_fmt, cp);
		}

		va_end(cp);

		error->irritant = irritant;
	} else {
		error->irritant = NULL;
	}

	return error;
}

static void drop_error(struct patch_error *error)
{
	if (error->irritant) {
		xfree(cast(char*, error->irritant));
	}
	xfree(error);
}

void reset_error(void)
{
	for (struct patch_error *error=last_error; error;) {
		struct patch_error *tmp = error;

		error = tmp->next;

		drop_error(tmp);
	}

	last_error = NULL;
}

struct patch_error *acquire_error(void)
{
	if (last_error) {
		struct patch_error *ret = last_error;
		last_error = NULL;
		return ret;
	}

	return NULL;
}

#undef push_error
patch_status push_error(patch_status code,
			const char *origin,
			const char *message,
			const char *irritant_fmt,
			...)
{
	struct patch_error *error;
	va_list ap;

	va_start(ap, irritant_fmt);

	error = make_error(code, origin, message, irritant_fmt, ap);

	va_end(ap);

	error->next = last_error;
	last_error  = error;

	return code;
}
