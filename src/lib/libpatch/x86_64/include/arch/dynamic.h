#ifndef LIBPATCH_X86_64_DYNAMIC_H
#define LIBPATCH_X86_64_DYNAMIC_H

#include <signal.h>

extern void ret_handler(void);

extern void generic_handler(void);
extern void gpr_handler(void);

extern void dynamic_handler(void);

extern void dynamic_handler_indirect_call(void);

extern void libpatch_on_trap(int sig, siginfo_t *info, void *ucontext);

#endif	/* LIBPATCH_X86_64_DYNAMIC_H */
