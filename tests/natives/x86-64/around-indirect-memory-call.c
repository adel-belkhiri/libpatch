/*
 * To be sure that the instruction will be patchable, make it a 5-byte call
 * using REX prefix (0x40).
 *
 * rex rex call *(%rsp)
 */
#define TEST_BRANCH_INSN ".byte 0x40, 0x40, 0xff, 0x14, 0x24"
#include "around-indirect-memory-branch.c"
