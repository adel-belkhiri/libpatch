/* Generate NOP bytes large enough to guaranteed installation of a patch. */
#if __x86_64__
#  define ENSURE_PATCHABLE				\
	asm volatile (".byte 0x0f, 0x1f, 0x44, 0x00, 0x00")
#else
#  error "architecture not supported"
#endif
