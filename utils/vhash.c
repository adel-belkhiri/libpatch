/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 *
 * utils/vhash.c - Fast and lightweigh static hash table.
 *
 * There's two implementation here.
 *
 * The `hash_t' is a classic with separate chaining for collision resolution.
 * This implementation does not aim to be crazy fast, but only practical.
 *
 * The `vhash_t' is read-only and is designed to have super fast lookups and
 * minimal memory overhead.  The dense hash map of the sparsehash library is
 * faster though, but has some down side compared to this implementation.
 *
 *   1. It's in C++
 *   2. Memory overhead is huge
 *
 * So if the vhash_t is immutable, how can we add things to it?  The key idea
 * here is to use hash_t for construction of the table and then call
 * `hash_to_vhash' to create an equivalent independent table.
 *
 * Both tables require that the elements in it are of fixed size.  They also
 * require a bucket count that is a power of 2.
 *
 * Here's how vhash is implemented:
 *
 *   hash_t:
 *     size_t element_size
 *     size_t bucket_count
 *     counts_and_offsets[2 * bucket_count]
 *     buckets[bucket_count]:
 *       size_t keys[counts_and_offsets[i]]
 *       void *elements[counts_and_offsets[i]]
 *
 *  This is all in a single chunk of memory.  All the meta-information, the keys
 *  and the elements.
 *
 *  `counts_and_offsets' is a list of pairs.  Every pairs describe the number of
 *  element in a bucket and its offsets in the `buckets' section.
 *
 *  `keys' is a sorted list of the keys mapped to the elements in the bucket.
 *
 * The function `vhash_for_each' can be used for fast reading of the elements in
 * the table in an ordered fashion.
 *
 * `find_vhash_row' can be used to find the list of keys and elements where a
 * key could potentially be found.  Having these lists, one can then do a binary
 * search on the keys and return the corresponding element.  Since the search is
 * done on the keys and not the elements, the latter can be of huge size without
 * affecting performance of the search.
 */

#include <stdlib.h>
#include <unistd.h>

#include "core/const.h"
#include "mem/alloc.h"
#include "utils/vhash.h"

int cmp_hash_node(const void *A, const void *B)
{
	const struct hash_node *a, *b;

	a = A;
	b = B;

	if (a->key < b->key) {
		return -1;
	}

	if (a->key > b->key) {
		return 1;
	}

	return 0;
}

hash_t *make_hash(size_t bucket_cnt, size_t elem_size)
{
	hash_t *table;

	assert_pow2(bucket_cnt);

	table = xmalloc(sizeof(struct hash) +
			sizeof(struct hash_node*) *
			bucket_cnt);

	table->elem_size  = elem_size;
	table->bucket_cnt = bucket_cnt;

	for (size_t i=0; i<bucket_cnt; ++i) {
		table->buckets[i] = NULL;
	}

	return table;
}

static void copy_list(struct hash_node *fhead, struct hash_node **to, size_t elem_size)
{
	struct hash_node *thead;

	thead = NULL;

	while (fhead) {

		struct hash_node *new = xmalloc(sizeof(struct hash_node) + elem_size);

		new->next = thead;
		thead     = new;

		thead->key = fhead->key;

		memcpy(thead->blob, fhead->blob, elem_size);

		fhead = fhead->next;
	}

	*to = thead;
}

hash_t *copy_hash(hash_t *of)
{
	hash_t *new = xmalloc(sizeof(struct hash) +
			      sizeof(struct hash_node*) *
			      of->bucket_cnt);

	new->elem_size  = of->elem_size;
	new->bucket_cnt = of->bucket_cnt;

	for(size_t i=0; i<new->bucket_cnt; ++i) {
		copy_list(of->buckets[i], &new->buckets[i],
			  new->elem_size);
	}

	return new;
}

void drop_hash(hash_t *table)
{
	for (size_t i=0; i<table->bucket_cnt; ++i) {
		struct hash_node *p;

		p = table->buckets[i];

		while (p) {

			struct hash_node *tmp = p->next;
			xfree(p);
			p = tmp;
		}
	}

	xfree(table);
}

void del_hash(hash_t *table, size_t key)
{
	struct hash_node **pp, *p;
	size_t bucket_cnt;

	bucket_cnt = table->bucket_cnt;
	pp         = &table->buckets[key & (bucket_cnt - 1)];

	while (NULL != (p = *pp)) {

		if (p->key == key) {
			*pp = p->next;
			xfree(p);
			break;
		}

		pp = &p->next;
	}
}

void *find_hash(hash_t *table, size_t key)
{
	struct hash_node *node;
	size_t bucket_cnt;
	void *ret;

	ret        = NULL;
	bucket_cnt = table->bucket_cnt;
	node       = table->buckets[key & (bucket_cnt - 1)];

	while (node) {

		if (node->key == key) {
			ret = &node->blob;
			break;
		}

		node = node->next;
	}

	return ret;
}

void put_unique_hash(hash_t *table, size_t key, void *element)
{
	struct hash_node *node;
	size_t index;
	size_t elem_size;
	size_t bucket_cnt;

	bucket_cnt = table->bucket_cnt;
	elem_size  = table->elem_size;

	index = key & (bucket_cnt - 1);
	node  = xmalloc(sizeof(struct hash_node) + elem_size);

	memcpy(node->blob, element, elem_size);

	node->next = table->buckets[index];
        node->key  = key;
	table->buckets[index] = node;
}

static inline size_t vhash_count(const vhash_t *vhash, size_t in_bucket)
{
	return vhash->counts_and_offsets[2 * in_bucket];
}

static inline size_t vhash_offset(const vhash_t *vhash, size_t in_bucket)
{
	return vhash->counts_and_offsets[2 * in_bucket + 1];
}

static inline void *vhash_keys(vhash_t *vhash, size_t in_bucket)
{
	return (cast(void*, vhash) +
		sizeof(vhash_t) +
		sizeof(size_t) * vhash->bucket_cnt * 2 +
		sizeof(size_t) * vhash_offset(vhash, in_bucket));
}

static inline void *vhash_elements(vhash_t *vhash, size_t in_bucket)
{
	return (cast(void*, vhash) +
		/* Struct. */
		sizeof(vhash_t) +
		/* counts and offest. */
		sizeof(size_t) * vhash->bucket_cnt * 2 +
		/* Keys */
		vhash->total_cnt * sizeof(size_t) +
		vhash_offset(vhash, in_bucket) * vhash->elem_size);
}

vhash_t *hash_to_vhash(hash_t *from,
		       size_t elem_size, void (*transform)(void *helement, void *velement))
{
	vhash_t *table;
	size_t sum;
	size_t *counts_and_offsets;
	size_t bucket_cnt;
	size_t total_size;
	size_t orig_elem_size;

	orig_elem_size = from->elem_size;
	bucket_cnt     = from->bucket_cnt;

	/* First pass count the number of elements. */
	counts_and_offsets = xcalloc(bucket_cnt, 2 * sizeof(size_t));
	sum = 0;

	for (size_t i=0; i<bucket_cnt; ++i) {

		struct hash_node *node;

		for (node=from->buckets[i]; node; node=node->next) {
			++counts_and_offsets[2 * i];
		}

		if (counts_and_offsets[2 * i]) {
			counts_and_offsets[2 * i + 1] = sum;
			sum += counts_and_offsets[2 * i];
		}
	}

	total_size = (sizeof(struct vhash) +
		      sizeof(size_t) * bucket_cnt * 2 +
		      sizeof(size_t) * sum + /* Keys */
		      elem_size * sum);

	/* Extra padding to avoid false sharing. */
	total_size += (cache_l1_size - (total_size % cache_l1_size));

	table = xmemalign(cache_l1_size, total_size);

	table->elem_size  = elem_size;
	table->bucket_cnt = bucket_cnt;
	table->total_cnt  = sum;

	memcpy(table->counts_and_offsets, counts_and_offsets,
	       sizeof(size_t) * bucket_cnt * 2);


	/* Second pass copy elements */
	for (size_t i=0; i<bucket_cnt; ++i) {

		void *elements;
		size_t *keys;
		size_t node_size;
		size_t cnt;
		void *buf, *cur, *el;

		cnt = vhash_count(table, i);

		if (0 == cnt) {
			continue;
		}

		node_size = sizeof(struct hash_node) + orig_elem_size;

		buf      = xcalloc(cnt, node_size);
		keys     = vhash_keys(table, i);
		elements = vhash_elements(table, i);

		cur = buf;
		for (struct hash_node *node=from->buckets[i]; node; node=node->next) {
			memcpy(cur, node, node_size);
			cur += node_size;
		}

		qsort(buf, cnt, node_size, cmp_hash_node);

		cur = buf;
		el  = elements;
		for (size_t j=0; j<cnt; ++j) {
			keys[j] = cast(struct hash_node*, cur)->key;
			transform(cast(struct hash_node*, cur)->blob, el);
			el  += elem_size;
			cur += node_size;
		}

		xfree(buf);
	}

	xfree(counts_and_offsets);

	return table;
}

void drop_vhash(vhash_t *table)
{
	xfree(table);
}

void find_vhash_row(vhash_t *table, size_t key, size_t **keys, void **elements, size_t *count)
{
	size_t index;

	index     = key & (table->bucket_cnt - 1);
	*count    = vhash_count(table, index);
	*keys     = vhash_keys(table, index);
	*elements = vhash_elements(table, index);
}


void vhash_for_each(vhash_t *table, void *closure,
		    void (*k)(void *, size_t, size_t *, void **))
{
	for (size_t i=0; i<table->bucket_cnt; ++i) {

		void **elements;
		size_t *keys;
		size_t cnt;

                cnt      = vhash_count(table, i);
		keys     = vhash_keys(table, i);
                elements = vhash_elements(table, i);

		if (cnt > 0) {
			k(closure, cnt, keys, elements);
		}
	}
}
