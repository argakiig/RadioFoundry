// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "bht_aprs.h"

static bht_aprs_t aprs;
static bt_at_t bt;
static uint32_t now;

static void feed(const uint8_t *data, size_t n)
{
	for (size_t i = 0; i < n; i++)
		bht_aprs_byte(&aprs, &bt, data[i], now);
}

static void text(const char *s)
{
	feed((const uint8_t *)s, strlen(s));
}

int main(void)
{
	ax25_frame_t frame = { .control = AX25_CONTROL_UI, .pid = AX25_PID_NONE };
	uint8_t data[AX25_FRAME_MAX + 2], out[AX25_FRAME_MAX];
	assert(ax25_addr_parse("N0CALL", 6, &frame.src));
	assert(ax25_addr_parse("APRS", 4, &frame.dst));
	frame.info = (const uint8_t *)">BENCH";
	frame.info_len = 6;
	size_t n = ax25_encode(&frame, data, sizeof(data));
	assert(n > 0);
	uint16_t crc = ax25_fcs(data, n);
	data[n] = crc;
	data[n + 1] = crc >> 8;
	bt_at_init(&bt);
	assert(!aprs.seen && !bt.present);
	text("+VER:APRS_V200\r\n");
	assert(bt.present && bt.aprs_board);
	text("+APRS:~~");
	feed(data, n + 2);
	text("~");
	assert(aprs.seen && aprs.frames == 1);
	assert(bht_aprs_read(&aprs, out, sizeof(out)) == n);
	assert(memcmp(out, data, n) == 0);
	assert(!bht_aprs_read(&aprs, out, sizeof(out)));
	text("+APRS:~");
	feed(data, n + 2);
	text("~+APRS:~");
	feed(data, n + 2);
	text("~");
	assert(aprs.frames == 2 && aprs.dropped == 1);
	assert(!bht_aprs_read(&aprs, out, n - 1));
	assert(!bht_aprs_read(&aprs, out, sizeof(out)));
	data[n] ^= 1;
	text("+APRS:~");
	feed(data, n + 2);
	text("~");
	assert(aprs.bad_fcs == 1 && !bht_aprs_read(&aprs, out, sizeof(out)));
	text("+APRS:~+PTTKEY=1\r\n");
	assert(!bt_at_ptt(&bt));
	now += 150;
	text("+PTTKEY=1\r\n");
	assert(bt_at_ptt(&bt));
	text("+DISC=01:23:45:67:89:AB\r\n");
	assert(!bt_at_ptt(&bt));
	puts("BHT APRS framing passed");
}
