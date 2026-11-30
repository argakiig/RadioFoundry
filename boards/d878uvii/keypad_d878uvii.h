// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
#ifndef D878UVII_KEYPAD_H
#define D878UVII_KEYPAD_H

#include "d878uvii.h"
#include "input/keymatrix/keymatrix.h"

#define KEY_DRIVES		8u	// PE7..PE14, shared with the LCD data bus
#define KEY_SENSES		6u	// PA10, PA14, PE1, PB1, PB2, PC5
#define N			KEYMATRIX_NONE

// [drive][sense] key bit numbers, row major. Drive rows 0..7 = PE7..PE14 (bit 0 on PE7); sense columns 0..5 =
// PA10, PA14, PE1, PB1, PB2, PC5. The bottom two PC5 crossings were checked on both handhelds.
static const uint8_t map[KEY_DRIVES * KEY_SENSES] = {
	//       PA10     PA14     PE1      PB1      PB2      PC5
	/* PE7  */ N, N, N, KEY_MENU, KEY_AB,     KEY_1,
	/* PE8  */ N, N, N, KEY_UP,   KEY_VFO_MR, KEY_2,
	/* PE9  */ N, N, N, KEY_DOWN, N,          KEY_3,
	/* PE10 */ N, N, N, KEY_7,    N,          KEY_4,
	/* PE11 */ N, N, N, KEY_8,    N,          KEY_5,
	/* PE12 */ N, N, N, KEY_9,    N,          KEY_6,
	/* PE13 */ N, N, N, KEY_HASH, N,          KEY_0,
	/* PE14 */ N, N, N, KEY_EXIT, N,          KEY_STAR,
};
// PF1 is the upper side button, PF2 the lower side button, and PF3 the teal top button.
static const uint8_t direct[KEY_SENSES] = { KEY_PTT, KEY_PF2, KEY_PF1, N, KEY_PF3, N };
static const keymatrix_t d878uvii_keymatrix = { .rows = KEY_DRIVES, .cols = KEY_SENSES, .map = map, .direct = direct };
#undef N

#endif
