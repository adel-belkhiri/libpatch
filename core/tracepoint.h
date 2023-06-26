#ifndef LIBPATCH_CORE_TRACEPOINT_H
#define LIBPATCH_CORE_TRACEPOINT_H

#ifdef CONFIG_WITH_TRACEPOINTS

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winline"
#  include "tracepoint-def.h"
#pragma GCC diagnostic pop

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

#  define tracepoint(...)             do { } while(0)
#  define tracepoint_enabled(...)     false
#  define tracepoint_if_enabled(...)  do { } while(0)

#endif	/* ENABLE_TRACEPOINTS */

#endif
