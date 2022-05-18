/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef LIBPATCH_UTILS_ATOMIC_H
#define LIBPATCH_UTILS_ATOMIC_H

#include <errno.h>

#include <pthread.h>

typedef bool              spinlock_t;
typedef pthread_rwlock_t  rwlock_t;
typedef pthread_mutex_t   mutex_t;

__notnull
static inline bool atomic_acquire_spinlock(spinlock_t *lock)
{
	for (;;) {

		bool busy;

		busy = __atomic_load_n(lock, __ATOMIC_RELAXED);

		if (!busy &&
		    __atomic_compare_exchange_n(lock, &busy, true,
						true,
						__ATOMIC_ACQUIRE,
						__ATOMIC_RELAXED)) {
			break;
		}
	}

	return true;
}

__notnull
static inline bool atomic_release_spinlock(spinlock_t *lock)
{
	__atomic_clear(lock, __ATOMIC_RELEASE);

	return false;
}

__notnull
static inline bool atomic_acquire_wrlock(rwlock_t *lock)
{
	int err = pthread_rwlock_wrlock(lock);

	if (unlikely(err == EDEADLK)) {
		panic("Deadlock condition detected");
	}

	return true;
}

__notnull
static inline bool atomic_acquire_try_wrlock(rwlock_t *lock)
{
	int err = pthread_rwlock_trywrlock(lock);

	if (EAGAIN == err) {
		return false;
	}

	if (unlikely(EDEADLK == err)) {
		panic("Deadlock condition detected");
	}

	return true;
}

__notnull
static inline bool atomic_acquire_rdlock(rwlock_t *lock)
{
	int err = pthread_rwlock_rdlock(lock);

	if (unlikely(err == EDEADLK)) {
		panic("Deadlock condition detected");
	} else if (unlikely(err == EAGAIN)) {
		pthread_yield();
		err = pthread_rwlock_rdlock(lock);
		if (unlikely(err == EAGAIN)) {
			panic("Still too many reader on rwlock");
		}
	}

	return true;
}

__notnull
static inline bool atomic_release_rwlock(rwlock_t *lock)
{
	int err = pthread_rwlock_unlock(lock);

	if (unlikely(0 == err)) {
		panic("Failed to release rwlock: %s", strerror(err));
	}

	return false;
}

#define atomic_load(X)         __atomic_load(X, __ATOMIC_RELAXED)
#define atomic_load_into(X, Y) __atomic_load(X, Y, __ATOMIC_RELAXED)

#define with_spinlock(LOCK)         WITH_CONTEXT(atomic_acquire_spinlock,    atomic_release_spinlock, LOCK)
#define with_wrlock(LOCK)           WITH_CONTEXT(atomic_acquire_wrlock,      atomic_release_rwlock,   LOCK)
#define with_rdlock(LOCK)           WITH_CONTEXT(atomic_acquire_rdlock,      atomic_release_rwlock,   LOCK)

#endif
