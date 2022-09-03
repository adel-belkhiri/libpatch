#ifndef LIBPATCH_CORE_LOG_H
#define LIBPATCH_CORE_LOG_H

#ifdef ENABLE_TRACEPOINTS

#include <lttng/tracef.h>

#  ifndef tracef
#    define tracef(ARGS...) lttng_ust_tracef(ARGS)
#  endif

#else

#  define tracef(...)                static_assert(1, "")

#endif	/* ENABLE_TRACEPOINTS */

#endif
