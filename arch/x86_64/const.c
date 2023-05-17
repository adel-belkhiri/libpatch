/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2023 Olivier Dion <odion@efficios.com>
 */

#include "arch/internal.h"
#include "core/const.h"

static bool get_data_cache_line_size_intel(size_t *result)
{
	for (size_t k=0; ; ++k) {

		u32 eax, ebx;

		cpuid(0x4, k, &eax, &ebx, NULL, NULL);

		switch (eax & 0b11111) {
		case 0:		/* No more cache !*/
			return false;
		case 1:		/* Data. */
			break;
		case 2:		/* Instruction. */
			continue;
		case 3:		/* Unified. */
			continue;
		default:	/* Reserved. */
			continue;
		}

		/* Check for level 1. */
		if (1 != ((eax >> 5) & 0b111)) {
			continue;
		}

		*result = (ebx & 0xfff) + 1;

		return true;
	}
}

static bool get_instruction_cache_line_size_intel(size_t *result)
{
	for (size_t k=0; ; ++k) {

		u32 eax, ebx;

		cpuid(0x4, k, &eax, &ebx, NULL, NULL);

		switch (eax & 0b11111) {
		case 0:		/* No more cache !*/
			return false;
		case 1:		/* Data. */
			continue;
		case 2:		/* Instruction. */
			break;
		case 3:		/* Unified. */
			continue;
		default:	/* Reserved. */
			continue;
		}

		/* Check for level 1. */
		if (1 != ((eax >> 5) & 0b111)) {
			continue;
		}

		*result = (ebx & 0xfff) + 1;

		return true;
	}
}

static bool get_cache_line_sizes_intel(size_t *data, size_t *insn)
{
	return  get_data_cache_line_size_intel(data) &&
		get_instruction_cache_line_size_intel(insn);
}

static bool get_cache_line_sizes_amd(size_t *data, size_t *insn)
{
	u32 ecx, edx;

	cpuid(0x80000005, 0, NULL, NULL, &ecx, &edx);

	*data = ecx & 0xff;
	*insn = edx & 0xff;

	return true;
}

bool get_cache_line_sizes_arch(size_t *data, size_t *insn)
{
	u32 ebx, ecx, edx;

	cpuid(0x0, 0, NULL, &ebx, &ecx, &edx);

	if ((ebx == 0x68747541) &&
	    (edx == 0x69746e65) &&
	    (ecx == 0x444d4163)) {
		return get_cache_line_sizes_amd(data, insn);
	} else if ((ebx == 0x756e6547) &&
		   (edx == 0x49656e69) &&
		   (ecx == 0x6c65746e)) {
		return get_cache_line_sizes_intel(data, insn);
	} else {
		return false;
	}

}
