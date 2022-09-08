#ifndef LIBPATCH_CORE_THREAD_H
#define LIBPATCH_CORE_THREAD_H

#include <unistd.h>
#include <time.h>

extern patch_err apply_to_all_threads(int (*proc)(void *data, pid_t), void *data);
extern int resume_thread_computation_for(pid_t tid, time_t sec, long nsec);

#endif
