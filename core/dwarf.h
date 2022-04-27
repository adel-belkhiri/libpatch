#ifndef LIBPATCH_CORE_DWARF_H
#define LIBPATCH_CORE_DWARF_H

#include "libpatch/patch.h"

extern patch_err init_dwarf(char **debuginfo_path);
extern patch_err fini_dwarf(void);
extern patch_err dwarf_addr_info(uptr addr, uptr *faddr, size_t *size, const char **fsym);
extern patch_err dwarf_sym_info(const char *sym, uptr *faddr, size_t *size);

#endif
