#ifndef LIBPATCH_CORE_DYNAMIC_H
#define LIBPATCH_CORE_DYNAMIC_H

#include <libpatch/patch.h>

#include "arch/probe.h"
#include "core/tls.h"
#include "core/trampoline.h"

extern uptr dynamic_tp_entry_pre(struct probe_descriptor *pd,
				 struct patch_exec_context *ctx);

extern uptr dynamic_tp_entry_pre_with_post(struct tls_infos *infos,
					   struct probe_descriptor *pd,
					   struct patch_exec_context *ctx);


extern uptr dynamic_tp_entry_post(struct tls_infos *infos,
				  struct patch_exec_context *ctx);

extern uptr dynamic_tp_fentry(struct tls_infos *infos,
			      struct probe_descriptor *pd,
			      struct patch_exec_context *ctx);

#endif	/* LIBPATCH_CORE_DYNAMIC_H */
