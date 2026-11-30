// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
#include <assert.h>
#include <stdio.h>
#include "d878_bench_unit.h"

static hal_chip_t current = { .uid = { D878_UID0, D878_UID1, D878_UID2 } };
static bool report_uid = true;

static bool read_chip(hal_chip_t *chip)
{
	*chip = current;
	return report_uid;
}

static const hal_system_t system_hal = { .chip = read_chip };
const board_t board = { .system = &system_hal };

int main(void)
{
	assert(d878_bench_unit_matches());
	for (unsigned i = 0; i < 3; i++) {
		current.uid[i] ^= 1u;
		assert(!d878_bench_unit_matches());
		current.uid[i] ^= 1u;
	}
	report_uid = false;
	assert(!d878_bench_unit_matches());
	puts("D878 UID policy passed");
}
