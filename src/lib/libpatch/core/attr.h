#ifndef LIBPATCH_CORE_ATTR_H
#define LIBPATCH_CORE_ATTR_H

#include <libpatch/patch.h>

struct patch_attr {
	unsigned int           version;
	enum patch_abi         abi;
	enum patch_trap_policy trap_policy;
	enum patch_state       initial_state;
};

extern struct patch_attr default_attr;

libpatch_static_assert(sizeof(struct patch_attr) == sizeof(patch_attr),
		       "Bad sizeof struct patch_attr",
		       bad_sizeof_struct_patch_attr);

#endif	/* LIBPATCH_CORE_ATTR_H */
