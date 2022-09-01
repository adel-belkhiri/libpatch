#ifndef LIBPATCH_CORE_THREAD_H
#define LIBPATCH_CORE_THREAD_H

#include <unistd.h>

extern patch_err apply_to_all_threads(int (*proc)(void *data, pid_t), void *data);

#endif
