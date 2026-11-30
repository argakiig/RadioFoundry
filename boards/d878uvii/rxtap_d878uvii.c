// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Bench candidate on PC1. Neither the signal nor its response is verified on this board.
#include "config.h"

#if CONFIG_AIR
#include "air/air_tap.h"
#include "audio/adc_pcm/adc_pcm.h"
#include "d878uvii.h"
#include "hal_time.h"
#include "mcu_io.h"
#include "pins.h"

#define SAMPLE_RATE 16000u
#define TIMER_HZ 120000000u
#define SAMPLE_TIMER MCU_TIM(6u)
#define SAMPLE_IRQ_PRIORITY 3u
#define RING_LEN 1024u

static uint16_t samples[RING_LEN];
static adc_pcm_t ring;
static air_softmodem_t softmodem;
static volatile uint32_t ticks;
static uint32_t start_us, dropped_seen;
static bool conversion_started;
static uint16_t last_sample;

__attribute__((hot)) void MCU_TIM6_HANDLER(void)
{
	MCU_TIM_SR(SAMPLE_TIMER) = 0;
	if (conversion_started)
		last_sample = mcu_adc_sample_value();
	conversion_started = mcu_adc_sample_start();
	adc_pcm_put(&ring, last_sample);
	ticks++;
}

static void tap_stop(void)
{
	NVIC_DisableIRQ(MCU_TIM6_IRQn);
	MCU_TIM_DIER(SAMPLE_TIMER) = 0;
	MCU_TIM_CR1(SAMPLE_TIMER) = 0;
	MCU_TIM_SR(SAMPLE_TIMER) = 0;
	NVIC_ClearPendingIRQ(MCU_TIM6_IRQn);
}

static bool tap_start(void)
{
	mcu_tim_clock_on(6u);
	tap_stop();
	mcu_pin_analog(PIN_ADC_RF_SENSE);
	mcu_adc_sample_init(ADC_RF_SENSE);
	last_sample = 2048u;
	adc_pcm_init(&ring, samples, RING_LEN, 12u, last_sample);
	ticks = 0;
	dropped_seen = 0;
	MCU_TIM_CR1(SAMPLE_TIMER) = MCU_TIM_CR1_URS;
	MCU_TIM_PSC(SAMPLE_TIMER) = 0;
	MCU_TIM_ARR(SAMPLE_TIMER) = TIMER_HZ / SAMPLE_RATE - 1u;
	MCU_TIM_EGR(SAMPLE_TIMER) = MCU_TIM_EGR_UG;
	MCU_TIM_SR(SAMPLE_TIMER) = 0;
	MCU_TIM_DIER(SAMPLE_TIMER) = MCU_TIM_DIER_UIE;
	NVIC_SetPriority(MCU_TIM6_IRQn, SAMPLE_IRQ_PRIORITY);
	NVIC_EnableIRQ(MCU_TIM6_IRQn);
	start_us = hal_micros();
	conversion_started = mcu_adc_sample_start();
	MCU_TIM_CR1(SAMPLE_TIMER) |= MCU_TIM_CR1_CEN;
	return true;
}

static uint16_t tap_read(int16_t *buf, uint16_t max)
{
	uint32_t dropped = ring.dropped;
	if (dropped != dropped_seen) {
		dropped_seen = dropped;
		adc_pcm_flush(&ring);
		return 0;
	}
	return adc_pcm_read(&ring, buf, max);
}

static uint32_t tap_time(void)
{
	uint32_t taken;
	uint16_t queued;
	do {
		taken = ticks;
		queued = adc_pcm_count(&ring);
	} while (taken != ticks);
	return start_us + (uint32_t)((uint64_t)(taken - queued) * 1000000u / SAMPLE_RATE);
}

static const hal_baseband_t tap = {
	.rx_rate_hz = SAMPLE_RATE, .rx_channels = 1,
	// Start with the measured D578UV digital tap response as a hypothesis.
	.rx_lo_hz = 25u, .rx_hi_hz = 3000u, .rx_slope_hz = 25u,
	.rx_start = tap_start, .rx_read = tap_read, .rx_stop = tap_stop,
	.now_us = hal_micros, .rx_time_us = tap_time,
};

void d878uvii_air_setup(void (*lock)(void), void (*unlock)(void))
{
	static air_tap_cfg_t cfg = { .bb = &tap, .sm = &softmodem, .fit_flags = AIR_FIT_UNTESTED };
	cfg.lock = lock;
	cfg.unlock = unlock;
	air_tap_setup(&cfg);
}
#endif
