/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/wait.h>

#include <semaphore.h>

#include "core/const.h"
#include "core/last-error.h"
#include "core/thread.h"
#include "core/log.h"
#include "sys/sleep.h"

static pid_t current_tracee = -1;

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

	current_tracee =  tid;

	proc(data, tid);
out:
	close(task_fd);
detach:
	detach_from_tracee();
}

static patch_status do_apply_to_all_threads(pid_t skip, int task_dir_fd,
					    int (*proc)(void *data, pid_t),
					    void *data)
{
	DIR *dirp;
	struct dirent *dirent;
	patch_status err = PATCH_BUG;

	dirp = fdopendir(task_dir_fd);

	if (!dirp) {
		err = PATCH_ERR_SYS;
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

patch_status apply_to_all_threads(int (*proc)(void *data, pid_t),
				  void *data,
				  void (*after_fork_parent)(void *data),
				  void (*after_fork_child)(void *data),
				  void (*before_exit_child)(void *data))
{
#ifdef ENABLE_COVERAGE
#define FLUSH_COVERAGE() __gcov_flush()
	extern void __gcov_flush();
#else
#define FLUSH_COVERAGE() do { } while(0)
#endif

	int status;
	int task_dir_fd;
	pid_t me;
	pid_t cpid;
	sem_t *sem;
	patch_status ret = PATCH_BUG;

	task_dir_fd = open("/proc/self/task", O_DIRECTORY | O_RDONLY);

	if (task_dir_fd < 0) {
		ret = push_error(PATCH_ERR_SYS,
				 "failed to open /proc/self/task",
				 "#:error %s",
				 strerror(errno));
		goto out;
	}

	assert(sizeof(sem_t) <= system_page_size);

	sem = mmap(NULL, system_page_size,
		   PROT_READ | PROT_WRITE,
		   MAP_ANONYMOUS | MAP_SHARED, -1, 0);

	if (MAP_FAILED == sem) {
		ret = push_error(PATCH_ERR_SYS,
				 "failed to allocate semaphore",
				 "#:error %s",
				 strerror(errno));
		goto mmap_failed;
	}

	if (sem_init(sem, 1, 0) < 0) {
		ret = push_error(PATCH_ERR_SYS,
				 "failed to initialized semaphore",
				 "#:error %s",
				 strerror(errno));
		goto sem_init_failed;
	}

	me   = gettid();
	cpid = fork();

	switch (cpid) {
	case -1:
		panic("Could not fork() - %m");
	case 0:
		while (0 != sem_wait(sem)) {
			if (EINTR != errno) {
				_exit(EXIT_FAILURE);
			}
		}

		if (after_fork_child) {
			after_fork_child(data);
		}

		ret = do_apply_to_all_threads(me, task_dir_fd, proc, data);

		if (before_exit_child) {
			before_exit_child(data);
		}

		FLUSH_COVERAGE();

		_exit(ret);
	default: { }

	}

	/* If failed, then waitpid should tell us. */
	(void) prctl(PR_SET_PTRACER, cpid, 0, 0, 0);

	/* Possible to failed? */
	sem_post(sem);

	while (1) {
		pid_t got;

		if (after_fork_parent) {
			after_fork_parent(data);
		}

		got = waitpid(cpid, &status, 0);

		if (got < 0) {

			if (EINTR == errno) {
				continue;
			} else if (ECHILD == errno) {
				break;
			} else {
				panic("waitpid() - %m");
			}
		}

		break;
	}

	/* In any case, remove the tracer. */
	(void) prctl(PR_SET_PTRACER, 0, 0, 0, 0);

	if (WIFEXITED(status)) {

		status = WEXITSTATUS(status);

		if (PATCH_OK == status) {
			ret = PATCH_OK;
		} else {
			ret = push_error(status,
					 "error in forked child",
					 NULL);
		}
	} else {
		ret = push_error(PATCH_ERR_SYS,
				 "forked child terminated abruptly",
				 NULL);
	}

	sem_destroy(sem);
sem_init_failed:
	munmap(sem, system_page_size);
mmap_failed:
	close(task_dir_fd);
out:
	return ret;
}

int resume_thread_computation_for(pid_t tid, time_t sec, long nsec)
{
	int err;

	tracef("restarting thread %d for sec=%zu; nsec=%zu", tid, sec, nsec);

	err = ptrace(PTRACE_DETACH, tid, NULL, 0);

	if (err < 0) {
		goto out;
	}

	sleep_for(sec, nsec);

	tracef("interrupting thread %d", tid);

	err = ptrace(PTRACE_SEIZE, tid, NULL, 0);

	if (err < 0) {
		tracef("failed to seize %d", tid);
	}

	err = ptrace(PTRACE_INTERRUPT, tid, NULL, 0);

	if (err < 0) {
		goto out;
	}

	err = wait_until_event_stop(tid);
out:
	return err;
}

void detach_from_tracee(void)
{
	if (current_tracee > 0) {
		ptrace(PTRACE_DETACH, current_tracee, NULL, NULL);
		current_tracee = -1;
	}
}
