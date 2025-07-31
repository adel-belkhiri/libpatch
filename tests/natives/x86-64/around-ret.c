/*
 * To be sure that the instruction will be patchable, make it a 5-byte return.
 *
 * rex rex rex rex ret
 */
#define TEST_BRANCH_INSN ".byte 0x40, 0x40, 0x40, 0x40, 0xc3"
#include "around-indirect-memory-branch.c"
