#include "internal-arch.h"
        .text
        .global i_am_generic_trampoline
i_am_generic_trampoline:
        .skip GENERIC_TRAMPOLINE_SIZE_ARCH
