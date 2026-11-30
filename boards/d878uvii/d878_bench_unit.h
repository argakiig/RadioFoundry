// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Bind a write-capable bench image to the unit whose measurements informed it.
#ifndef D878_BENCH_UNIT_H
#define D878_BENCH_UNIT_H

#include "board.h"
#include "hal_system.h"

#if !defined(D878_UID0) || !defined(D878_UID1) || !defined(D878_UID2)
#error "Bind this image to three UID words from the target's DebugLink chip command"
#endif

static inline bool d878_bench_unit_matches(void)
{
	hal_chip_t chip;
	return board.system && board.system->chip && board.system->chip(&chip) &&
	       chip.uid[0] == D878_UID0 && chip.uid[1] == D878_UID1 && chip.uid[2] == D878_UID2;
}

#endif
