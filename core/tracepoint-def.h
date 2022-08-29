#undef LTTNG_UST_TRACEPOINT_PROVIDER
#define LTTNG_UST_TRACEPOINT_PROVIDER libpatch

#undef LTTNG_UST_TRACEPOINT_INCLUDE
#define LTTNG_UST_TRACEPOINT_INCLUDE "core/tracepoint-def.h"

#if !defined(LIBPATCH_CORE_TRACEPOINT_DEF_H) || defined(LTTNG_UST_TRACEPOINT_HEADER_MULTI_READ)
#define LIBPATCH_CORE_TRACEPOINT_DEF_H

#include <lttng/tracepoint.h>

#endif	/* LIBPATCH_CORE_TRACEPOINT_DEF_H */

#include <lttng/tracepoint-event.h>
