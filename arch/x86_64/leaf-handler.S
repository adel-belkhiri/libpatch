	/*
	 * SPDX-License-Identifier: LGPL-2.1-only
	 *
	 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 	 */

#include "common.s"

	.text

	.global leaf_handler
	.type leaf_handler, %function
leaf_handler:
	save_leaf_context
	align_stack %rsi
	call dynamic_tp_leaf_entry
	restore_stack
	restore_leaf_context
	ret

	.global leaf_post_handler
	.type leaf_post_handler, %function

leaf_post_handler:
	/* Save red-zone. */
	lea -128(%rsp), %rsp

	/* Simulate call. */
	push %rdi

	save_leaf_post_context
	align_stack %rdi
	call dynamic_post_tp_leaf_entry
	restore_stack
	restore_leaf_post_context
	ret

	.global generic_leaf_handler
	.type generic_leaf_handler, %function
generic_leaf_handler:
	save_leaf_context
	save_xmm
	align_stack %rsi
	call dynamic_tp_leaf_entry
	restore_stack
	restore_xmm
	restore_leaf_context
	ret

	.global leaf_post_handler
	.type leaf_post_handler, %function
generic_leaf_post_handler:

	/* Save red-zone. */
	lea -128(%rsp), %rsp

	/* Simulate call. */
	push %rdi

	save_leaf_post_context
	save_xmm
	align_stack %rdi
	call dynamic_post_tp_leaf_entry
	restore_stack
	restore_xmm
	restore_leaf_post_context
	ret
