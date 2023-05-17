#ifndef LIBPATCH_X86_64_DYNAMIC_H
#define LIBPATCH_X86_64_DYNAMIC_H

#include <signal.h>

extern void ret_handler(void);
extern void ret_post_handler(void);

extern void generic_handler(void);
extern void generic_post_handler(void);

enum handler_type {
	HANDLER_GENERIC,
	HANDLER_RET,
};

extern void on_trap(int sig, siginfo_t *info, void *ucontext);

#endif	/* LIBPATCH_X86_64_DYNAMIC_H */
