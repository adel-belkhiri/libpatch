/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <stdarg.h>

#include "core/internal.h"
#include "mem/alloc.h"
#include "utils/buf.h"
#include "utils/bv.h"

struct node {

	bool immediate;

	union {
		const char *str;
		size_t offset;
	};

	size_t      size;
};

static char *err_buf;
static size_t err_size;
static bv_t *bv;
static struct node *nodes;

int last_err = PATCH_BUG;

void init_err(void)
{
	buf_new(nodes);
	bv = make_bytevector(128);
}

void fini_err(void)
{
	if (err_buf) {
		xfree(err_buf);
		err_buf  = NULL;
		err_size = 0;
	}

	buf_del(nodes);

	xfree(bv);
	bv = NULL;
}

#undef err_pushi
void err_pushi(const char *str, size_t size)
{
	struct node node = {
		.str       = str,
		.size      = size,
		.immediate = true
	};

	buf_push(nodes, &node);
}

void err_pushf(const char *fmt, ...)
{
	va_list ap, cp;
	size_t old_cnt;
	size_t left;
	int size;
	struct node node;

	va_start(ap, fmt);
	va_copy(cp, ap);

	old_cnt = bv->cnt;
	left    = bv->capacity - bv->cnt;

	size = vsnprintf(cast(char*, bv->bytes + bv->cnt), left, fmt, ap);

	if (unlikely(size < 0)) {
		panic("vnsprintf() returned negative value: %m");
	}

	if (cast(size_t, size) > left) {
		bv = grow_bytevector(bv, cast(size_t, size) - left);
		left = bv->capacity - bv->cnt;
 		vsnprintf(cast(char*, bv->bytes + bv->cnt), left, fmt, cp);
	}

	bv->cnt += size;

	va_end(ap);

	node.offset    = old_cnt;
	node.size      = cast(size_t, size);
	node.immediate = false;

	buf_push(nodes, &node);
}

void err_reset(void)
{
	reset_bytevector(bv);
	buf_clear(nodes);
}

const char *flush_err(const char *errstr)
{
	size_t total_size;
	size_t errstr_size;
	char prefix[4 + 1];
	struct node *it;
	char *cur;

	errstr_size = strlen(errstr);
	/* +2 = ": " */
	total_size  = errstr_size + 2;

	/* First pass. +4 = " <- " */
	buf_for_each(it, nodes) {
		total_size += it->size + sizeof(prefix) - 1;
	}

	/* '\n' + Null terminated. */
	total_size += 2;

	if (total_size > err_size) {
		err_buf  = xrealloc(err_buf, total_size);
		err_size = total_size;
	}

	cur = err_buf;

	memcpy(cur, errstr, errstr_size);
	cur += errstr_size;
	cur[0] = ':';
	cur[1] = ' ';
	cur += 2;

	/* Second pass. */
	while (1 < buf_cnt(nodes)) {

		const char *str;

		it = buf_pop(nodes);

		if (it->immediate) {
			str = it->str;
		} else {
			str = cast(char*, bv->bytes) + it->offset;
		}

		memcpy(cur, str, it->size);
		cur += it->size;

		snprintf(prefix, sizeof(prefix), " <- ");
		memcpy(cur, prefix, sizeof(prefix) - 1);
		cur += sizeof(prefix) - 1;
	}

	if (1 == buf_cnt(nodes)) {

		const char *str;

		it = buf_pop(nodes);

		if (it->immediate) {
			str = it->str;
		} else {
			str = cast(char*, bv->bytes) + it->offset;
		}

		memcpy(cur, str, it->size);
		cur += it->size;
	}

	cur[0] = '\n';
	cur[1] = '\0';

	return err_buf;
}

const char *err_map_str(patch_err err)
{
	size_t index;

	static const char *errors[] = {
		"BUG",
		"OK",
		"EINVAL",
		"ENOTSUP",
		"EFINI",
		"EFAIL",
		"ESYS",
		"ECONF",
		"ENEXIST",
		"EEXIST",
		"EDISASM",
		"EDWARF",
		"EINIT",
		"ETRAMP",
	};

	err += 1;

	assert(err > 0);

	index = cast(size_t, err);

	assert(index < array_size(errors));

	return errors[index];
}
