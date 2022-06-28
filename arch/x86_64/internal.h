static inline bool is_patch_leaf(const struct patch_struct *patch)
{
	return 1 == patch->tp.dfunc->arch.is_leaf;
}
