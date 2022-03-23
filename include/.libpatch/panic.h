extern void patch_panic(const char *file, int linum, const char *func_name, const char *fmt, ...) __noreturn;
extern void (*panic_hook)(const char *, int, const char *);

#define panic(ARGS...) patch_panic(__FILE__, __LINE__, __PRETTY_FUNCTION__, ##ARGS)
