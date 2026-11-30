// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
#include <assert.h>
#include <stdint.h>

#include "d878_nand_policy.h"

int main(void)
{
	const uint32_t settings = 0x011000u;
	const uint32_t settings_size = 0x008000u;
	const uint32_t flash_size = 0x1a60000u;

	assert(!d878_nand_span_allowed(0, settings, 4, settings, settings_size, flash_size));
	assert(d878_nand_span_allowed(1, settings, 4, settings, settings_size, flash_size));
	assert(d878_nand_span_allowed(1, 0x018ffcu, 4, settings, settings_size, flash_size));
	assert(!d878_nand_span_allowed(1, 0x018ffcu, 5, settings, settings_size, flash_size));
	assert(!d878_nand_span_allowed(1, 0x019000u, 4, settings, settings_size, flash_size));
	assert(!d878_nand_span_allowed(1, settings - 1u, 4, settings, settings_size, flash_size));
	assert(!d878_nand_span_allowed(1, settings, 0, settings, settings_size, flash_size));
	assert(d878_nand_span_allowed(2, 0x019000u, 4096, settings, settings_size, flash_size));
	assert(d878_nand_span_allowed(2, 0x00120000u, 4096, settings, settings_size, flash_size));
	assert(!d878_nand_span_allowed(2, UINT32_MAX - 4u, 8, settings, settings_size, flash_size));
	assert(!d878_nand_span_allowed(2, flash_size, 1, settings, settings_size, flash_size));
	return 0;
}
