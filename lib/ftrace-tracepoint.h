#undef LTTNG_UST_TRACEPOINT_PROVIDER
#define LTTNG_UST_TRACEPOINT_PROVIDER ftrace

#undef LTTNG_UST_TRACEPOINT_INCLUDE
#define LTTNG_UST_TRACEPOINT_INCLUDE "lib/ftrace-tracepoint.h"

#if !defined(LIBFTRACE_TRACEPOINT_DEF_H) || defined(LTTNG_UST_TRACEPOINT_HEADER_MULTI_READ)
#define LIBFTRACE_TRACEPOINT_DEF_H

#include <lttng/tracepoint.h>

LTTNG_UST_TRACEPOINT_EVENT(
    ftrace,
    push,
    LTTNG_UST_TP_ARGS(
	    const char *, symbol
    ),
    LTTNG_UST_TP_FIELDS(
        lttng_ust_field_string(symbol, symbol)
    )
)

LTTNG_UST_TRACEPOINT_EVENT(
    ftrace,
    pop,
    LTTNG_UST_TP_ARGS(
	    const char *, symbol
    ),
    LTTNG_UST_TP_FIELDS(
	    lttng_ust_field_string(symbol, symbol)
    )
)

LTTNG_UST_TRACEPOINT_EVENT(
    ftrace,
    unwind,
    LTTNG_UST_TP_ARGS(
	    size_t, stack_index
    ),
    LTTNG_UST_TP_FIELDS(
	    lttng_ust_field_integer(size_t, stack_index, stack_index)
    )
)

#endif	/* LIBFTRACE_TRACEPOINT_DEF_H */

#include <lttng/tracepoint-event.h>
