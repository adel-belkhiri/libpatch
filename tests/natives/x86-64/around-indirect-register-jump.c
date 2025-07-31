/*
 * To be sure that the instruction will be patchable, make it a 5-byte jump.
 */
#define TEST_BRANCH_INSN ".byte 0x40, 0x40, 0x40, 0xff, 0xe0"
#include "around-indirect-register-branch.c"
