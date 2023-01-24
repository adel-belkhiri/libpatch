#undef LTTNG_UST_TRACEPOINT_PROVIDER
#define LTTNG_UST_TRACEPOINT_PROVIDER libpatch

#undef LTTNG_UST_TRACEPOINT_INCLUDE
#define LTTNG_UST_TRACEPOINT_INCLUDE "core/tracepoint-def.h"

#if !defined(LIBPATCH_CORE_TRACEPOINT_DEF_H) || defined(LTTNG_UST_TRACEPOINT_HEADER_MULTI_READ)
#define LIBPATCH_CORE_TRACEPOINT_DEF_H

#include <lttng/tracepoint.h>

LTTNG_UST_TRACEPOINT_EVENT(
    libpatch,
    x86_64_patch,
    LTTNG_UST_TP_ARGS(
        uintptr_t, origin,
        uint8_t*, sizes,
        size_t, sizes_count,
        const char *, algorithm
    ),
    LTTNG_UST_TP_FIELDS(
        lttng_ust_field_integer(uintptr_t, origin, origin)
        lttng_ust_field_sequence(uint8_t, sizes, sizes, size_t, sizes_count)
        lttng_ust_field_string(algorithm, algorithm)
    )
)

#endif	/* LIBPATCH_CORE_TRACEPOINT_DEF_H */

#include <lttng/tracepoint-event.h>
