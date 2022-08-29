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

#  define TRACEPOINT(TP, ARGS...) tracepoint(libpatch, TP, ##ARGS)
#  define TRACEPOINT_IF_ENABLED(TP, ARGS...)			\
	do {							\
		if (tracepoint_enabled(libpatch, TP)) {		\
			do_tracepoint(libpatch, TP, ##ARGS);	\
		}						\
	} while(0)

#else

#  define TRACEPOINT(...)            static_assert(1, "")
#  define TRACEPOINT_IF_ENABLED(...) static_assert(1, "")

#endif	/* ENABLE_TRACEPOINTS */

#endif
