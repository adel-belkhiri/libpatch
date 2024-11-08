/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * utils/buf.h - Stretch buffer
 *
 * Stretch buffer are like stack.  You can push and pop them.  What's nice about
 * them is that you can manipulate the raw pointer. Thus, you can use direct
 * access with [] if you're sure that the index is in range.
 *
 * Stretch buffer are also generic, and do type checking, refusing to compile if
 * you got it wrong.  Who needs template?
 *
 * To use them, you should first declare a pointer to some type.  Then, you can
 * use the buf_new() to dynamically allocate a new buffer for that type.  When
 * done, use buf_del() on the same pointer.
 *
 * You can buf_push(), buf_pop() and buf_peek() on a buffer, you can also
 * buf_clear() and buf_fit() them.
 *
 * Finally, it's possible to iterate over a buffer with buf_for_each() and
 * buf_for_each_reverse().
 */


#ifndef LIBPATCH_UTILS_BUF_H
#define LIBPATCH_UTILS_BUF_H

#include <string.h>

#if !defined(BUF_MALLOC) || !defined(BUF_FREE) || !defined(BUF_REALLOC) || !defined(BUF_CALLOC)
#  define BUF_MALLOC  xmalloc
#  define BUF_CALLOC  xcalloc
#  define BUF_FREE    xfree
#  define BUF_REALLOC xrealloc
#  include "utils/alloc.h"
#endif

#ifdef DEBUG
#  define BUF_DEFAULT_SIZE 1
#else
#  ifndef BUF_DEFAULT_SIZE
#    define BUF_DEFAULT_SIZE 128
#  endif
#endif

struct buf {
	size_t count;
	size_t len;
	char blob[];
};

/* Helpers */
#define buf_padding(_buf)   paddingof(struct buf, typeof(*(_buf)))
#define buf_sizeof(_buf)    sizeof(*(_buf))
#define buf_typeof(_buf)    typeof(*(_buf))
#define buf_container(_buf) container_of(((void*)_buf) - buf_padding(_buf), struct buf, blob)

cattr_no_profile
static inline void *buf_new(unsigned esize, unsigned padding)
{
	struct buf *container;
	size_t size = sizeof(struct buf) + padding + BUF_DEFAULT_SIZE * esize;

	container = BUF_CALLOC(1, size);
	container->count = 0;
	container->len = BUF_DEFAULT_SIZE;
	return container->blob + padding;
}
#define buf_new(buf) buf = buf_new(buf_sizeof(buf), buf_padding(buf))

#define buf_del(BUF)				\
	({					\
		BUF_FREE(buf_container(BUF));	\
		BUF = NULL;			\
	})


cattr_no_profile
static inline void *buf_push(struct buf *container, void *elem, size_t esize, size_t padding)
{
	if (container->count == container->len) {
		size_t len = container->len << 1;
		container = BUF_REALLOC(container, sizeof(struct buf) + padding + len * esize);
		container->len = len;
	}
	memcpy(container->blob + padding + container->count * esize, elem, esize);
	++container->count;
	return container->blob + padding;
}
#define buf_push(buf, elem)						\
	({								\
		_Static_assert(typecheck(typeof(buf), typeof(elem)), "buf typecheck failed"); \
		buf = (buf_typeof(buf)*)buf_push(buf_container(buf),	\
						 elem, buf_sizeof(buf), buf_padding(buf)); \
	})

cattr_no_profile
static inline void *buf_alloc(struct buf *container, void **pelem, size_t esize, size_t padding)
{
	void *elem;

	if (container->count == container->len) {
		size_t len = container->len << 1;
		container = BUF_REALLOC(container, sizeof(struct buf) + padding + len * esize);
		container->len = len;
	}

	elem = container->blob + padding + container->count * esize;

	memset(elem, '\0', esize);

	++container->count;

	*pelem = elem;

	return container->blob + padding;
}

#define buf_alloc_primitive(ID, BUF)					\
	({								\
		typeof (BUF) ID;					\
									\
		BUF = (buf_typeof(BUF)*)buf_alloc(buf_container(BUF),	\
						  (void**)&ID,		\
						  buf_sizeof(BUF),	\
						  buf_padding(BUF));	\
		ID;							\
	})

#define buf_alloc(BUF)						\
	buf_alloc_primitive(MAKE_ID(buf_alloc), BUF)


cattr_no_profile
static inline void *buf_pushv(struct buf *container, void *elem, size_t cnt, size_t esize, size_t padding)
{
	if (container->count + cnt  >= container->len) {

		size_t len;

		len = container->len;

		do {
			len <<= 1;
		} while (container->count + cnt >= len);

		container = BUF_REALLOC(container, sizeof(struct buf) + padding + len * esize);
		container->len = len;
	}

	for (size_t i=0; i<cnt; ++i) {
		memcpy(container->blob + padding + (container->count + i) * esize,
		       elem, esize);
		++elem;
	}

	container->count += cnt;

	return container->blob + padding;
}
#define buf_pushv(buf, elem, cnt)					\
	({								\
		_Static_assert(typecheck(typeof(buf), typeof(elem)), "buf typecheck failed"); \
		buf = (buf_typeof(buf)*)buf_pushv(buf_container(buf),	\
						  elem, cnt, buf_sizeof(buf), buf_padding(buf)); \
	})

cattr_no_profile
static inline void *buf_peek(struct buf *container, size_t esize, size_t padding)
{
	if (0 == container->count) {
		return NULL;
	}

	return (void*)(container->blob + padding + esize * (container->count - 1));
}
#define buf_peek(buf) ((buf_typeof(buf)*)buf_peek(buf_container(buf), buf_sizeof(buf), buf_padding(buf)))

cattr_no_profile
static inline void *buf_pop(struct buf *container, size_t esize, size_t padding)
{
	if (0 == container->count) {
		return NULL;
	}
	return (void*)(container->blob + padding + esize * --container->count);
}
#define buf_pop(buf) ((buf_typeof(buf)*)buf_pop(buf_container(buf), buf_sizeof(buf), buf_padding(buf)))

cattr_no_profile
static inline void buf_clear(struct buf *container)
{
	container->count = 0;
}
#define buf_clear(buf) buf_clear(buf_container(buf))

cattr_no_profile
static inline void buf_truncate(struct buf *container, size_t at)
{
	assert(at <= container->count);
	container->count = at;
}
#define buf_truncate(buf, at) buf_truncate(buf_container(buf), at)

cattr_no_profile
static inline void *buf_fit(struct buf *container, size_t esize, size_t padding)
{
	if (0 == esize) {
		BUF_FREE(container);
		return NULL;
	}

	container->len = container->count;
	container = BUF_REALLOC(container,
				sizeof(struct buf) +
				padding +
				container->len * esize);

	return container->blob + padding;
}
#define buf_fit(buf) buf = buf_fit(buf_container(buf), buf_sizeof(buf), buf_padding(buf))

cattr_pure
cattr_no_profile
static inline size_t buf_cnt(struct buf *container)
{
	if (!container) {
		panic("null buffer");
	}
	return container->count;
}
#define buf_cnt(buf) buf_cnt(buf_container(buf))

#define buf_for_each_primitive(IT_ID, CNT_ID, pos, buf)			\
	for (size_t IT_ID=0, CNT_ID=buf_cnt(buf); IT_ID++<CNT_ID; pos=&buf[IT_ID])

#define buf_for_each(pos, buf)						\
	_Static_assert(typecheck(typeof(buf), typeof(pos)),		\
		       "buf typecheck");				\
	pos=buf;							\
	buf_for_each_primitive(MAKE_ID(buf_for_each_it),		\
			       MAKE_ID(buf_for_each_cnt),		\
			       pos, buf)


#define buf_for_each_reverse_primitive(it, pos, buf)		\
	for (ssize_t it=buf_cnt(buf)-1; it-->=0; pos=&buf[it])

#define buf_for_each_reverse(pos, buf)					\
	_Static_assert(typecheck(typeof(buf), typeof(pos)), "buf typecheck"); \
	pos=buf_peek(buf);						\
	buf_for_each_reverse_primitive(MAKE_ID(buf_for_each_reverse), pos, buf)


#endif
