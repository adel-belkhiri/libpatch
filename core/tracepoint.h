#ifndef LIBPATCH_CORE_TRACEPOINT_H
#define LIBPATCH_CORE_TRACEPOINT_H

#ifdef ENABLE_TRACEPOINTS

#  include "tracepoint-def.h"

#  ifndef tracepoint
#    define tracepoint(ARGS...) lttng_ust_tracepoint(ARGS)
#  endif

#  ifndef do_tracepoint
#    define do_tracepoint(ARGS...) lttng_ust_do_tracepoint(ARGS)
#  endif

#  ifndef tracepoint_enabled
#    define tracepoint_enabled(ARGS...) lttng_ust_tracepoint_enabled(ARGS)
#  endif

#  define tracepoint_if_enabled(TP, ARGS...)			\
	do {							\
		if (tracepoint_enabled(libpatch, TP)) {		\
			do_tracepoint(libpatch, TP, ##ARGS);	\
		}						\
	} while(0)

#else

#  define tracepoint(...)            static_assert(1, "")
#  define tracepoint_if_enabled(...) static_assert(1, "")

#endif	/* ENABLE_TRACEPOINTS */

#endif
