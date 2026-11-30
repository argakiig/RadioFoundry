// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
#ifndef D878_NAND_POLICY_H
#define D878_NAND_POLICY_H

#include <stdbool.h>
#include <stdint.h>

#ifndef D878_NAND_WRITE_LEVEL
#define D878_NAND_WRITE_LEVEL 0
#endif
#if D878_NAND_WRITE_LEVEL < 0 || D878_NAND_WRITE_LEVEL > 2
#error "NAND write level must be 0 (guarded), 1 (settings), or 2 (codeplug and IDDB)"
#endif

static inline bool d878_nand_span_allowed(unsigned level, uint32_t address, uint32_t count,
                                          uint32_t settings, uint32_t settings_size, uint32_t limit)
{
	if (count == 0 || address > limit || count > limit - address)
		return false;
	if (level == 1) {
		return address >= settings && count <= settings_size &&
		       address - settings <= settings_size - count;
	}
	return level == 2;
}

#endif
