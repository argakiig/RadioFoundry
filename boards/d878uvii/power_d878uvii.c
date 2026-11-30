// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII power: battery on PC0 (ADC ch10) through a divider. The physical power knob stopped the radio;
// the battery divider ratio/curve are unverified, so battery_mv is still the raw ADC scaled at the 3.3 V reference.
#include "d878uvii.h"
#include "pins.h"
#include "mcu_io.h"
#include "config.h"

#define BATTERY_SAMPLES	4u

static void init(void)
{
	mcu_pin_analog(PIN_ADC_BATT);
	mcu_pin_analog(PIN_ADC_AUX);
	mcu_adc_init();
}

// The physical power knob stopped the radio and USB; no software-controlled hold line is known.
static void latch(bool on)
{
	(void)on;
}

static uint16_t battery_mv(void)
{
	uint32_t sum = 0;
	for (uint32_t i = 0; i < BATTERY_SAMPLES; i++) {
		sum += mcu_adc_read(ADC_BATT);
	}
	// TODO: the real divider ratio. Raw 12-bit at the 3.3 V reference, averaged.
	return (uint16_t)(sum * 3300u / (4096u * BATTERY_SAMPLES));
}

static uint8_t battery_pct(void)
{
	// TODO: the battery curve (a 2-cell Li-ion runs ~8.4 V full to ~6.6 V empty before the divider).
	uint16_t mv = battery_mv();
	if (mv >= 8400u) {
		return 100;
	}
	if (mv <= 6600u) {
		return 0;
	}
	return (uint8_t)((mv - 6600u) * 100u / (8400u - 6600u));
}

// The physical volume knob drives PC2 (ADC channel 12).
static int8_t volume(void)
{
	return (int8_t)((uint32_t)mcu_adc_read(ADC_AUX) * 100u / 4095u);
}

static bool switch_on(void)
{
	// PA0 read low while the radio was running, so it cannot be used as an active-high on/off indication.
	return true;
}

static void led(uint8_t which, bool on)
{
	// TODO: the status LED (the board has CAP_LED_RGB).
	(void)which;
	(void)on;
}

const hal_power_t d878uvii_power = {
	.init = init,
	.latch = latch,
	.battery_mv = battery_mv,
	.battery_pct = battery_pct,
	.volume = volume,
	.switch_on = switch_on,
	.led = led,
};
