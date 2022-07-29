#ifndef LIBPATCH_X86_64_DISASM_H
#define LIBPATCH_X86_64_DISASM_H

struct dfunc_arch {
	size_t *bb_entries;
	size_t  bb_entries_cnt;
	u8      is_leaf:1;
	u8      has_indirect_jump:1;
	u8      has_ret:1;
};

#endif
