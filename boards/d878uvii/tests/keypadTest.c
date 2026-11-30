// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
#include <assert.h>
#include <stdio.h>
#include "keypad_d878uvii.h"

int main(void)
{
	uint8_t senses[KEY_DRIVES] = { 0 };
	senses[6] = 1u << 5;	// PE13/PC5 is the zero key
	assert(keymatrix_decode(&d878uvii_keymatrix, 0, senses) == (1u << KEY_0));
	senses[6] = 0;
	senses[7] = 1u << 5;	// PE14/PC5 is the star key
	assert(keymatrix_decode(&d878uvii_keymatrix, 0, senses) == (1u << KEY_STAR));
	senses[7] = 0;
	senses[0] = 1u << 3;	// PE7/PB1 is the menu key
	assert(keymatrix_decode(&d878uvii_keymatrix, 0, senses) == (1u << KEY_MENU));
	puts("D878 keypad crossings passed");
}
