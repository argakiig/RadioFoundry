// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII keys and encoder. The keypad's drive lines are PE7-PE14, the same pins as the LCD data bus
// (display_d878uvii.c); the two users take d878uvii_lcdbus_lock() around each burst. A scan drives one drive line
// low at a time (active low) and reads six sense lines with pull-ups: PA10, PA14, PE1, PB1, PB2, PC5. The channel
// knob is a quadrature encoder on PC8/PC9, sampled on both edges of either (EXTI 8 and 9). The core debounces the raw key mask.
//
// d878uvii_lcdbus_lock()/unlock() are defined in display_d878uvii.c (declared in d878uvii.h).
//
// The keypad crossings and direct inputs were measured on an assembled D878UVII with the raw USB key probe.
#include "d878uvii.h"
#include "config.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "keypad_d878uvii.h"
#include "input/quadrature/quadrature.h"

#define KEY_DRIVE_MASK		((uint16_t)(0xFFu << KEY_DRIVE_SHIFT))

#define ENC_LINES		((1u << 8) | (1u << 9))	// EXTI 8 and 9: PC8, PC9

static quad_dec_t enc;
static int32_t enc_taken;

// Bit c of the sense mask set when sense line c reads low (a key held shorts its sense line to a driven-low drive line)
static uint8_t read_senses_low(void)
{
	uint8_t low = 0;
	if (!mcu_pin_read(PIN_KEY_SENSE0)) {
		low |= 1u << 0;
	}
	if (!mcu_pin_read(PIN_KEY_SENSE1)) {
		low |= 1u << 1;
	}
	if (!mcu_pin_read(PIN_KEY_SENSE2)) {
		low |= 1u << 2;
	}
	if (!mcu_pin_read(PIN_KEY_SENSE3)) {
		low |= 1u << 3;
	}
	if (!mcu_pin_read(PIN_KEY_SENSE4)) {
		low |= 1u << 4;
	}
	if (!mcu_pin_read(PIN_KEY_SENSE5)) {
		low |= 1u << 5;
	}
	return low;
}

static uint32_t scan_matrix(void)
{
	uint8_t row_low[KEY_DRIVES];

	d878uvii_lcdbus_lock();
	// Take the shared lines from the LCD as push-pull outputs, idle high (no row driven). PE1 (a sense line) and PE15
	// (RD) are not in the mask, so they are untouched.
	mcu_pin_out(KEY_DRIVE_PORT, KEY_DRIVE_MASK, true, false);
	hal_delay_us(5);
	uint8_t idle_low = read_senses_low();
	for (uint8_t r = 0; r < KEY_DRIVES; r++) {
		mcu_port_put(KEY_DRIVE_PORT, 0, (uint16_t)(1u << (KEY_DRIVE_SHIFT + r)));	// drive r low
		hal_delay_us(5);
		row_low[r] = read_senses_low();
		mcu_port_put(KEY_DRIVE_PORT, (uint16_t)(1u << (KEY_DRIVE_SHIFT + r)), 0);	// back high
	}
	mcu_port_put(KEY_DRIVE_PORT, KEY_DRIVE_MASK, 0);	// park high for the next LCD burst
	d878uvii_lcdbus_unlock();
	return keymatrix_decode(&d878uvii_keymatrix, idle_low, row_low);
}

static uint8_t enc_ab(void)
{
	return QUAD_AB(mcu_pin_read(PIN_ENC_A), mcu_pin_read(PIN_ENC_B));
}

void MCU_EXTI9_5_HANDLER(void)
{
	mcu_exti_clear(ENC_LINES);
	quad_sample(&enc, enc_ab());
}

static void init(void)
{
	// PA14 is a key input, so freeing JTAG alone is not enough: release SWD as well.
	mcu_swd_release();
	mcu_pin_out(KEY_DRIVE_PORT, KEY_DRIVE_MASK, true, false);
	mcu_pin_in(PIN_KEY_SENSE0, MCU_PULL_UP);
	mcu_pin_in(PIN_KEY_SENSE1, MCU_PULL_UP);
	mcu_pin_in(PIN_KEY_SENSE2, MCU_PULL_UP);
	mcu_pin_in(PIN_KEY_SENSE3, MCU_PULL_UP);
	mcu_pin_in(PIN_KEY_SENSE4, MCU_PULL_UP);
	mcu_pin_in(PIN_KEY_SENSE5, MCU_PULL_UP);
	mcu_pin_in(PIN_ENC_A, MCU_PULL_UP);
	mcu_pin_in(PIN_ENC_B, MCU_PULL_UP);
#if CONFIG_BT_PTT
	d878uvii_bt_init();
#endif
	// Two steps per detent, resting where the lines are equal (to be checked on the radio)
	quad_init(&enc, 2, QUAD_REST_EQUAL, enc_ab());
	enc_taken = 0;
	mcu_exti_route(GPIOC, 8);
	mcu_exti_route(GPIOC, 9);
	mcu_exti_both_edges(ENC_LINES);
	mcu_exti_clear(ENC_LINES);
	mcu_exti_enable(ENC_LINES);
	NVIC_SetPriority(MCU_EXTI9_5_IRQn, 6);
	NVIC_EnableIRQ(MCU_EXTI9_5_IRQn);
}

static uint32_t scan(void)
{
	uint32_t m = scan_matrix();
#if CONFIG_BT_PTT
	m |= d878uvii_bt_scan();
#endif
	return m;
}

static int8_t encoder(void)
{
	return quad_take(&enc, &enc_taken);
}

static void encoder_stats(hal_encoder_stats_t *st)
{
	st->detents = enc.detents;
	st->transitions = enc.transitions;
	st->illegal = enc.illegal;
	st->reversals = enc.reversals;
	st->steps_per_detent = enc.steps;
}

const hal_input_t d878uvii_input = {
	.init = init,
	.scan = scan,
	.encoder = encoder,
	.encoder_stats = encoder_stats,
};
