// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII Bluetooth / APRS daughter board (the "BHT_BOARD"): a module on UART4 (PC10 TX, PC11 RX), 115200 8N1,
// its AT lines read by drivers/input/bt_at. The module's supply is unverified (TODO); it is assumed on at boot. Not
// every model has the module and no pin tells: the radio asks BT_AT_PROBE a few times at start and takes any answer
// as the module.
#include "config.h"
#include "d878uvii.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "input/bt_at/bt_at.h"

#if CONFIG_BT_PTT
#include <stdio.h>
#if CONFIG_APRS_RX
#include "bht_aprs.h"
#endif

#define BT_BAUD			115200u
#define BT_IRQ_PRIORITY		6
#define BT_PROBES		5u	// 200 ms apart
#define BT_PROBE_MS		200u
#define BT_KEY_MS		150u

static bt_at_t bt;
static uint32_t start_ms, key_ms, key_seen;
static uint8_t probes, key_bit_held = 0xFF;
#if CONFIG_APRS_RX
static bht_aprs_t bht;
#endif

void MCU_UART4_HANDLER(void)
{
	int32_t c = mcu_uart_take(MCU_UART4);
	if (c == MCU_UART_ERROR) {
		bt_at_error(&bt);
#if CONFIG_APRS_RX
		bht.prefix = 0;
		bht.in_frame = false;
#endif
	} else if (c != MCU_UART_NONE) {
#if CONFIG_APRS_RX
		bht_aprs_byte(&bht, &bt, (uint8_t)c, hal_millis());
#else
		bt_at_byte(&bt, (uint8_t)c);
#endif
	}
}

void d878uvii_bt_init(void)
{
	bt_at_init(&bt);
	mcu_pin_in(PIN_BT_RX, MCU_PULL_UP);
	mcu_pin_af(PIN_BT_TX, 8u, false);
	mcu_uart_start(MCU_UART4, BT_BAUD, true);
	NVIC_SetPriority(MCU_UART4_IRQn, BT_IRQ_PRIORITY);
	NVIC_EnableIRQ(MCU_UART4_IRQn);
	start_ms = hal_millis();
}

// From the key scan: the probe while nothing has answered, then PTT and the key bits
uint32_t d878uvii_bt_scan(void)
{
	uint32_t now = hal_millis();
	NVIC_DisableIRQ(MCU_UART4_IRQn);
	bool answered = bt.present;
#if CONFIG_APRS_RX
	// The combined board's framed APRS bytes go to the packet parser, and its AT key events use this path.
	bool present = answered;
#else
	bool present = bt.present && !bt.aprs_board;
#endif
	bool ptt = bt_at_ptt(&bt);
	uint32_t events = bt.key_events;
	uint8_t key = bt.key;
	NVIC_EnableIRQ(MCU_UART4_IRQn);
	if (!answered && probes < BT_PROBES && now - start_ms >= (uint32_t)probes * BT_PROBE_MS) {
		for (const char *s = BT_AT_PROBE; *s; s++) {
			mcu_uart_put(MCU_UART4, (uint8_t)*s);
		}
		probes++;
	}
	if (!present) {
		return 0;
	}
	if (events != key_seen) {
		key_seen = events;
		key_ms = now;
		key_bit_held = (key >= 1 && key <= 2) ? key - 1 : 0xFF;	// 01/02 as keys, others ignored (unverified)
	}
	uint32_t m = ptt ? 1u << KEY_PTT : 0u;
	if (key_bit_held != 0xFF && now - key_ms < BT_KEY_MS) {
		m |= 1u << key_bit_held;
	}
	return m;
}

void d878uvii_bht_diag(char *buf, uint8_t len)
{
	NVIC_DisableIRQ(MCU_UART4_IRQn);
	unsigned answered = bt.present;
	unsigned advertises_aprs = bt.aprs_board;
	unsigned links = bt.links;
	unsigned lines = bt.lines;
	unsigned packets = 0;
#if CONFIG_APRS_RX
	advertises_aprs |= bht.seen;
	packets = bht.frames;
#endif
	NVIC_EnableIRQ(MCU_UART4_IRQn);
	snprintf(buf, len, "bht reply=%u aprs=%u links=%u lines=%u frames=%u",
		answered, advertises_aprs, links, lines, packets);
}

#if CONFIG_APRS_RX
static bool frame_available(void)
{
	NVIC_DisableIRQ(MCU_UART4_IRQn);
	bool available = bt.aprs_board || bht.seen;
	NVIC_EnableIRQ(MCU_UART4_IRQn);
	return available;
}

static void frame_stop(void)
{
	NVIC_DisableIRQ(MCU_UART4_IRQn);
	bht.ready_n = bht.prefix = 0;
	bht.in_frame = false;
	NVIC_EnableIRQ(MCU_UART4_IRQn);
}

static bool frame_start(void)
{
	frame_stop();
	return true;
}

static uint16_t frame_read(uint8_t *data, uint16_t max)
{
	NVIC_DisableIRQ(MCU_UART4_IRQn);
	uint16_t n = bht_aprs_read(&bht, data, max);
	NVIC_EnableIRQ(MCU_UART4_IRQn);
	return n;
}

const hal_afsk_t d878uvii_bht_afsk = {
	.rx_start = frame_start,
	.rx_stop = frame_stop,
	.rx_frame_available = frame_available,
	.rx_frame_read = frame_read,
};
#endif

#endif
