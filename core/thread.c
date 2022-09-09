/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/wait.h>

#include <pthread.h>

#include "core/internal.h"
#include "sys/sleep.h"

static int wait_until_event_stop(pid_t tid)
{
	int err;

	tracef("start waiting for event stop for %d", tid);

	while (1) {

		int status;
		int sig;
		int ptrace_err;

		waitpid(tid, &status, __WALL);

		/* Dead? */
		if (!WIFSTOPPED(status)) {
			err = -1;
			break;
		}

		if (PTRACE_EVENT_STOP == (status >> 16)) {
			err = 0;
			break;
		}

		sig = WSTOPSIG(status);

		ptrace_err = ptrace(PTRACE_CONT, tid, NULL, sig);

		if (ptrace_err < 0) {
			err = ptrace_err;
			break;
		}
	}

	tracef("stop waiting for event stop for %d: %d", tid, err);

	return err;
}

static void apply_to_thread(pid_t tid, int task_dir_fd, const char *pathname,
			    int (*proc)(void *data, pid_t), void *data)
{
	int task_fd;
	int err;

	err = ptrace(PTRACE_SEIZE, tid, NULL, 0);

	if (err < 0) {
		tracef("failed to seize %d", tid);
		return;
	}

	task_fd = openat(task_dir_fd, pathname, O_PATH);

	if (task_fd < 0) {
		/*
		 * Thread is probably dead at that point.  We can still try to
		 * detach from it.  Not sure if doing otherwise would prevent
		 * from reaping it.  Anyway, the call will simply fail if it's
		 * the wrong thread.
		 */
		tracef("couldn't open task inode %d", tid);
		goto detach;
	}

	err = ptrace(PTRACE_INTERRUPT, tid, NULL);

	if (err < 0){
		tracef("failed to interrupt %d", tid);
		goto out;
	}

	err = wait_until_event_stop(tid);

	if (err < 0) {
		tracef("error while waiting for interrupt event of %d", tid);
		return;
	}

	tracef("applying procedure %p to %d", proc, tid);
	proc(data, tid);

out:
	close(task_fd);
detach:
	ptrace(PTRACE_DETACH, tid, NULL, 0);
}

static patch_err do_apply_to_all_threads(pid_t skip, int task_dir_fd,
					 int (*proc)(void *data, pid_t),
					 void *data)
{
	DIR *dirp;
	patch_err err;
	struct dirent *dirent;

	err = PATCH_EFAIL;

	dirp = fdopendir(task_dir_fd);

	if (!dirp) {
		goto out;
	}

	tracef("applying procedure %p to all thread", proc);
	while (NULL != (dirent = readdir(dirp))) {

		pid_t tid;
		int rd;

		rd = sscanf(dirent->d_name, "%d", &tid);

		if (1 != rd) {
			continue;
		}

		/* Don't apply to the thread that fork us to avoid deadlock! */
		if (tid == skip) {
			continue;
		}

		apply_to_thread(tid, task_dir_fd, dirent->d_name, proc, data);
	}

	closedir(dirp);

	err = PATCH_OK;
out:
	return err;
}

patch_err apply_to_all_threads(int (*proc)(void *data, pid_t),
			       void *data)
{
	extern void __gcov_flush();

	int status;
	int task_dir_fd;
	int err;
	patch_err ret;
	pid_t me;
	pid_t tracer;
	pthread_barrier_t *barrier;
	pthread_barrierattr_t barrier_attr;

	task_dir_fd = open("/proc/self/task", O_DIRECTORY | O_RDONLY);

	if (task_dir_fd < 0) {
		ret = PATCH_ESYS;
		tracef("Can't open /proc/self/task: %m");
		goto out;
	}

	err = pthread_barrierattr_init(&barrier_attr);
	if (0 != err) {
		tracef("pthread_barrierattr_init() - %s", strerror(err));
		ret = PATCH_ESYS;
		goto init_barrierattr_failed;
	}

	err = pthread_barrierattr_setpshared(&barrier_attr, PTHREAD_PROCESS_SHARED);
	if (0 != err) {
		tracef("pthread_barrierattr_setpshared() - %s", strerror(err));
		ret = PATCH_ESYS;
		goto setpshared_barrierattr_failed;
	}

	/*
	 * Apparently barrier has to be in a shared memory allocated space.  I
	 * though that PTHREAD_PROCESS_SHARED was enought since the tracer has
	 * a duplicate of the virtual space.
	 */
	assert(sizeof(pthread_barrier_t) <= system_page_size);
	barrier = mmap(NULL, system_page_size,
		       PROT_READ | PROT_WRITE,
		       MAP_SHARED | MAP_ANONYMOUS,
		       -1, 0);

	if (MAP_FAILED == barrier) {
		tracef("mmap() - %m");
		ret = PATCH_ESYS;
		goto failed_mmap_barrier;
	}

	err = pthread_barrier_init(barrier, &barrier_attr, 2);
	if (0 != err) {
		tracef("pthread_barrier_init() - %s", strerror(err));
		ret = PATCH_ESYS;
		goto failed_barrier_init;
	}

	me     = gettid();
	tracer = fork();

	switch (tracer) {
	case -1:
		panic("Could not fork() - %m");
	case 0:
		pthread_barrier_wait(barrier);
		ret = do_apply_to_all_threads(me, task_dir_fd, proc, data);
#ifdef ENABLE_COVERAGE
		__gcov_flush();
#endif
		_exit(ret);
	default: { }

	}
	(void)prctl(PR_SET_PTRACER, tracer, 0, 0, 0);
	pthread_barrier_wait(barrier);
	waitpid(tracer, &status, 0);
	(void)prctl(PR_SET_PTRACER, 0, 0, 0, 0);

	if (WIFEXITED(status)) {
		ret = status;
	} else {
		ret = PATCH_ESYS;
	}

	pthread_barrier_destroy(barrier);
failed_barrier_init:
	munmap(barrier, system_page_size);
failed_mmap_barrier:
setpshared_barrierattr_failed:
	pthread_barrierattr_destroy(&barrier_attr);
init_barrierattr_failed:
	close(task_dir_fd);
out:
	return ret;
}

int resume_thread_computation_for(pid_t tid, time_t sec, long nsec)
{
	int err;

	tracef("restarting thread %d for sec=%zu; nsec=%zu", tid, sec, nsec);

	err = ptrace(PTRACE_CONT, tid, NULL, 0);

	if (err < 0) {
		goto out;
	}

	sleep_for(sec, nsec);

	tracef("interrupting thread %d", tid);

	err = ptrace(PTRACE_INTERRUPT, tid, NULL, 0);

	if (err < 0) {
		goto out;
	}

	err = wait_until_event_stop(tid);
out:
	return err;
}
