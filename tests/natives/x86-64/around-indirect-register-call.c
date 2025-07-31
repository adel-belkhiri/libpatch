/*
 * To be sure that the instruction will be patchable, make it a 5-byte call.
 */
#define TEST_BRANCH_INSN ".byte 0x40, 0x40, 0x40, 0xff, 0xd0"
#include "around-indirect-register-branch.c"
