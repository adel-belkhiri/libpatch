/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_UTILS_VHASH_H
#define LIBPATCH_UTILS_VHASH_H

struct hash_node {
	struct hash_node *next;
	size_t key;
	void *blob[];
};

typedef struct hash {
	size_t elem_size;
	size_t bucket_cnt;
	struct hash_node *buckets[];
} hash_t;

typedef struct vhash {
	size_t elem_size;
	size_t bucket_cnt;
	size_t total_cnt;
	size_t counts_and_offsets[];
} vhash_t;

extern hash_t *make_hash(size_t bucket_cnt, size_t elem_size);
extern hash_t *copy_hash(hash_t *of);
extern void drop_hash(hash_t *table);
extern void del_hash(hash_t *table, size_t key);
extern void *find_hash(hash_t *table, size_t key);
extern void put_unique_hash(hash_t *table, size_t key, void *element);

extern vhash_t *hash_to_vhash(hash_t *from, size_t new_elem_size, void (*transform)(void *helement, void *velement));
extern void drop_vhash(vhash_t *table);
extern void vhash_for_each(vhash_t *table, void *closure, void (*k)(void * closure, size_t count, size_t *keys, void **elements));
extern void find_vhash_row(vhash_t *table, size_t key, size_t **keys, void **elements, size_t *count);

#endif
