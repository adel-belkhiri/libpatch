/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/wait.h>

#include <libunwind-ptrace.h>

#include <libpatch/patch.h>

#include "core/api.h"
#include "core/common.h"
#include "core/gc.h"
#include "core/last-error.h"
#include "core/log.h"
#include "core/olx.h"
#include "core/thread.h"
#include "sys/io.h"
#include "utils/buf.h"
#include "utils/list.h"

#define GC_GRACE_PERIOD_US 10000u

struct pflow_entry {
	struct cds_list_head node;
	struct region        region;
};

struct pflow {
	struct cds_list_head head;
	u64                  ref_cnt;
	void                 *data;
	void                 (*reclaim)(void*);
};

struct pool {
	struct pool  *next;
	struct region region;
};

struct mod {
	const char *name;
	void (*reclaim)(struct mod_region *, size_t);
	struct pool *pools;
	struct mod_region *to_reclaim;
};

#define for_each_module_pool(IT, MOD)		\
	for (IT=MOD->pools; IT; IT=IT->next)

static struct mod *modules;

struct pflow *make_pflow(void)
{
	struct pflow *pflow;

	pflow = xmalloc(sizeof(*pflow));

	pflow->ref_cnt = 1;

	CDS_INIT_LIST_HEAD(&pflow->head);

	pflow->data    = NULL;
	pflow->reclaim = NULL;

	return pflow;
}

static struct pflow *ref_pflow(struct pflow *pflow)
{
	pflow->ref_cnt++;
	return pflow;
}

void chain_pflow(struct pflow *pflow, uptr begin, size_t size)
{
	struct pflow_entry *entry = xmalloc(sizeof(*entry));

	entry->region.begin = begin;
	entry->region.size  = size;

	CDS_INIT_LIST_HEAD(&entry->node);

	cds_list_add_tail(&entry->node, &pflow->head);
}

void annotate_pflow(struct pflow *pflow,
		    void *data, void (*reclaim)(void*))
{
	pflow->data    = data;
	pflow->reclaim = reclaim;
}

void drop_pflow(struct pflow *pflow)
{
	struct pflow_entry *entry, *tmp;

	if (1 == pflow->ref_cnt) {

		cds_list_for_each_entry_safe(entry, tmp, &pflow->head, node) {
			xfree(entry);
		}

		if (pflow->reclaim) {
			assert(pflow->data);
			pflow->reclaim(pflow->data);
		}

		xfree(pflow);
	} else {
		--pflow->ref_cnt;
	}
}

static void make_pool(struct pool **head, uptr begin, size_t size)
{
	struct pool *pool;

	pool = xmalloc(sizeof(*pool));

	pool->region.begin = begin;
	pool->region.size  = size;

	pool->next = *head;
	*head      = pool;
}

static void drop_pool(struct pool *pool)
{
	xfree(pool);
}

static struct mod *make_module(const char *name,
			       void (*reclaim)(struct mod_region *, size_t))
{
	struct mod *mod;

	mod = buf_alloc(modules);

	mod->name    = name;
	mod->reclaim = reclaim;
	mod->pools   = NULL;

	buf_new(mod->to_reclaim);

	return mod;
}

static void drop_module(struct mod *mod)
{
	struct pool *pool, *next;

	pool = mod->pools;

	while (pool) {
		next = pool->next;
		drop_pool(pool);
		pool = next;
	}

	assert(0 == buf_cnt(mod->to_reclaim));

	buf_del(mod->to_reclaim);
}

patch_status init_gc(void)
{
	buf_new(modules);

	return PATCH_OK;
}

void fini_gc(void)
{
	struct mod *mod;

	buf_for_each(mod, modules) {
		drop_module(mod);
	}

	buf_del(modules);
}

gc_mod gc_register_module(const char *name,
			  void (*reclaim)(struct mod_region *, size_t))
{
	struct mod *mod = make_module(name, reclaim);

	return mod - modules;
}

void gc_add_pool(gc_mod mod_id, uptr begin, size_t size)
{
	struct mod *mod;

	assert(mod_id < buf_cnt(modules));

	mod = &modules[mod_id];

	make_pool(&mod->pools, begin, size);
}

static struct mod *find_module_of(uptr begin, size_t size)
{
	struct mod *mod;
	struct pool *pool;
	uptr end;

	end = begin + size;

	buf_for_each(mod, modules) {
		for_each_module_pool(pool, mod) {

			if (pool->region.begin <= begin &&
			    end <= region_end(&pool->region)) {
				return mod;
			}
		}
	}

	return NULL;
}

static struct pflow *bsearch_module_pflow(struct mod *mod, uptr ip)
{
	size_t lo, hi;
	struct mod_region *regions;

	tracef("searching pflow in module %s", mod->name);

	regions = mod->to_reclaim;
	lo      = 0;
	hi      = buf_cnt(regions);

	while (lo < hi) {

		size_t i;
		struct mod_region *cand;

		i    = (lo + hi) / 2;
		cand = &regions[i];

		if (ip < cand->begin) {
			hi = i;
		} else if (ip > cand->begin) {
			if (ip < (cand->begin + cand->size)) {
				return cand->pflow;
			}
			lo = i + 1;
		} else {
			return cand->pflow;
		}
	}

	return NULL;
}

static struct pflow *find_pflow(uptr ip)
{
	struct mod *mod;
	struct pflow *pflow;

	pflow = NULL;
	mod   = find_module_of(ip, 1);

	if (!mod) {
		goto out;
	}

	tracef("patch flow for %p in module %s",
	       cast(void*, ip), mod->name);

	pflow = bsearch_module_pflow(mod, ip);
out:
	return pflow;
}

static void mark(struct pflow *pflow, struct pflow_entry *entry)
{
	struct mod *mod;
	struct mod_region region;

	mod = find_module_of(entry->region.begin,
			     entry->region.size);
	assert(mod);

	region.begin = entry->region.begin;
	region.size  = entry->region.size;
	region.pflow = ref_pflow(pflow);

	buf_push(mod->to_reclaim, &region);
}

void gc_mark(struct pflow *pflow)
{
	struct pflow_entry *entry;

	cds_list_for_each_entry(entry, &pflow->head, node) {
		mark(pflow, entry);
	}

	drop_pflow(pflow);
}

static void wait_for_thread_pflow_entry(struct pflow_entry *entry, pid_t tid)
{
	unw_addr_space_t as;
	void *handle;
	unw_cursor_t cur;
	bool wait;
	int err;
	uptr start, end;

	start = entry->region.begin;
	end   = start + entry->region.size;

	tracef("checking critical region: %p-%p",
	       cast(void*, start), cast(void*, end));

	wait = true;
	while (wait) {

		size_t frame;

		(void)frame;

		err = resume_thread_computation_for(tid,
						    GC_GRACE_PERIOD_US / 1000000u,
						    GC_GRACE_PERIOD_US * 1000u);
		if (err < 0) {
			break;
		}

		as     = unw_create_addr_space(&_UPT_accessors, 0);
		handle = _UPT_create(tid);

		unw_set_caching_policy(as, UNW_CACHE_NONE);
		unw_init_remote(&cur, as, handle);

		wait  = false;
		frame = 0;
		do {
			unw_word_t ip;

			unw_get_reg(&cur, UNW_REG_IP, &ip);

			if (start <= ip && ip < end) {
				tracef("frame # %zu is in critical region", frame++);
				wait = true;
				break;
			}

		} while (unw_step(&cur) > 0);

		_UPT_destroy(handle);
		unw_destroy_addr_space(as);
	}
}

static void wait_for_thread_pflow(struct pflow *pflow, pid_t tid)
{
	struct pflow_entry *entry;

	tracef("thread %d is in a critical region", tid);
	cds_list_for_each_entry(entry, &pflow->head, node) {
		wait_for_thread_pflow_entry(entry, tid);
	}
	tracef("thread %d is now out of all critical regions", tid);
}

struct closure {
	u64  policies;
	int  fds[2];
};

static int check_pflows(void *closure_raw, pid_t tid)
{
	unw_addr_space_t as;
	void *handle;
	unw_cursor_t cur;
	struct pflow *pflow;
	struct closure *closure;

	closure = cast(struct closure*, closure_raw);

	as     = unw_create_addr_space(&_UPT_accessors, 0);
	handle = _UPT_create(tid);

	unw_init_remote(&cur, as, handle);

	tracef("gc: unwinding thread %d stack", tid);
	do {
		unw_word_t ip;

		unw_get_reg(&cur, UNW_REG_IP, &ip);

		pflow = find_pflow(ip);

	} while (!pflow && unw_step(&cur) > 0);

	_UPT_destroy(handle);
	unw_destroy_addr_space(as);

	if (pflow) {
		if (PATCH_GC_PATCH_SYNC & closure->policies) {
			wait_for_thread_pflow(pflow, tid);
		} else {
			/*
			 * Detach now from tracee to avoid imposing latency dues
			 * to our write.
			 */
			detach_from_tracee();
			safe_write(closure->fds[1],
				   &pflow,
				   sizeof(struct plow **));
		}
	}

	return 0;
}

/* Assuming regions never overlap. */
static int cmp_region(const void *A, const void *B)
{
	const struct mod_region *rA, *rB;

	rA = A;
	rB = B;

	if (rA->begin < rB->begin) {
		return -1;
	} else if (rA->begin > rB->begin) {
		return 1;
	}

	panic("Wrong assumption");
}

static void sort_modules_reclamations(void)
{
	struct mod *mod;

	buf_for_each(mod, modules) {
		qsort(mod->to_reclaim, buf_cnt(mod->to_reclaim),
		      sizeof(*mod->to_reclaim), cmp_region);
	}
}

static void close_write_side(void *raw_c)
{
	struct closure *c = raw_c;

	close(c->fds[1]);
}

static void close_read_side(void *raw_c)
{
	struct closure *c = raw_c;

	close(c->fds[0]);
}

static patch_status run_gc(uint64_t policies, struct pflow ***pkeep)
{
	struct closure c;
	struct pflow **keep;
	patch_status ret = PATCH_BUG;

	sort_modules_reclamations();

	if (pipe(c.fds) < 0) {
		ret = push_error(PATCH_ERR_SYS,
				 "failed to create pipe",
				 "#:error %s",
				 strerror(errno));
		goto out;
	}

	c.policies = policies;

	ret = apply_to_all_threads(check_pflows, &c,
				   close_write_side,
				   close_read_side,
				   close_write_side);
	buf_new(keep);

	while (1) {
		int rd;
		struct pflow *maybe_keep;

		rd = safe_read(c.fds[0],
			       &maybe_keep,
			       sizeof(maybe_keep));

		if (rd <= 0) {
			break;
		}

		buf_push(keep, &maybe_keep);
	}

	close(c.fds[0]);

	*pkeep = keep;
out:
	return ret;
}

/* FIXME: O(k * n * m) */
static void filter_module_reclamation(struct mod *mod,
				      struct pflow **preserved)
{
	for (size_t i=0; i<buf_cnt(preserved); ++i) {
		for (size_t j=0; j<buf_cnt(mod->to_reclaim); ++j) {

			struct pflow_entry *entry;
			struct mod_region *current;

			current = &mod->to_reclaim[j];

			cds_list_for_each_entry(entry, &(preserved[i]->head), node) {
				if (entry->region.begin == current->begin) {
					struct mod_region *last;

					drop_pflow(current->pflow);
					last = buf_pop(mod->to_reclaim);

					if (!last) {
						return;
					}

					mod->to_reclaim[j] = *last;

					goto next;
				}
			}
		}
	next: { }
	}
}

static void notify_modules(struct pflow **preserved)
{
	struct mod *mod;
	struct pflow **reclaim_later;

	buf_for_each(reclaim_later, preserved) {
		ref_pflow(*reclaim_later);
	}

	buf_for_each(mod, modules) {

		struct mod_region *region;

		filter_module_reclamation(mod, preserved);

		mod->reclaim(mod->to_reclaim, buf_cnt(mod->to_reclaim));

		buf_for_each(region, mod->to_reclaim) {
			drop_pflow(region->pflow);
		}

		buf_clear(mod->to_reclaim);
	}

	buf_for_each(reclaim_later, preserved) {
		gc_mark(*reclaim_later);
	}
}

__public
patch_status patch_gc(uint64_t what, uint64_t policies)
{
	API_ENTRY(api_ret);

	if (PATCH_GC_DFUNC & what) {
		flush_disasm_cache();
	}

	if (PATCH_GC_OLX & what) {
		diet_olx();
	}

	if (PATCH_GC_PATCH_SYNC & what) {

		struct pflow **preserved = NULL;

		api_ret = run_gc(policies, &preserved);

		if (PATCH_OK == api_ret) {
			notify_modules(preserved);
		}

		if (preserved) {
			buf_del(preserved);
		}
	} else {
		api_ret = PATCH_OK;
	}

	API_EXIT(api_ret);
}
