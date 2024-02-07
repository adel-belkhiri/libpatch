#ifndef LIBPATCH_CORE_THREAD_H
#define LIBPATCH_CORE_THREAD_H

#include <unistd.h>
#include <time.h>

#include <libpatch/patch.h>

extern patch_status apply_to_all_threads(patch_status (*proc)(void *data, pid_t),
					 void *data, void (*after_fork_parent)(void *data),
					 void (*after_fork_child)(void *data),
					 void (*before_exit_child)(void *data));
extern int resume_thread_computation_for(pid_t tid, time_t sec, long nsec);
extern void detach_from_tracee(void);

#endif
