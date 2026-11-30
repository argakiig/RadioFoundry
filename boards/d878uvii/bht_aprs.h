// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
#ifndef D878_BHT_APRS_H
#define D878_BHT_APRS_H

#include <string.h>
#include "aprs/ax25.h"
#include "input/bt_at/bt_at.h"

typedef struct {
	uint8_t frame[AX25_FRAME_MAX + 2];
	uint8_t ready[AX25_FRAME_MAX];
	uint32_t last_ms, frames, bad_fcs, dropped;
	uint16_t n, ready_n, crc;
	uint8_t prefix;
	bool in_frame, seen;
} bht_aprs_t;

static inline void bht_aprs_byte(bht_aprs_t *r, bt_at_t *bt, uint8_t c, uint32_t now)
{
	static const char prefix[] = "+APRS:";

	if (now - r->last_ms > 100u) {
		r->prefix = 0;
		r->in_frame = false;
	}
	r->last_ms = now;
	if (r->in_frame) {
		if (c == 0x7e) {
			if (r->n == 0)
				return;
			if (r->n < 18 || r->crc != 0xf0b8u) {
				r->bad_fcs++;
			} else if (r->ready_n) {
				r->dropped++;
			} else {
				memcpy(r->ready, r->frame, r->n - 2u);
				r->ready_n = r->n - 2u;
				r->frames++;
			}
			r->in_frame = false;
		} else if (r->n == sizeof r->frame) {
			r->dropped++;
			r->in_frame = false;
		} else {
			r->frame[r->n++] = c;
			r->crc = ax25_fcs_update(r->crc, c);
		}
		return;
	}
	if (r->prefix == sizeof prefix - 1u && c == 0x7e) {
		r->seen = true;
		r->in_frame = true;
		r->n = r->prefix = 0;
		r->crc = 0xffffu;
		return;
	}
	if (r->prefix < sizeof prefix - 1u && c == (uint8_t)prefix[r->prefix] &&
	    (r->prefix || (bt->n == 0 && bt->payload == 0))) {
		r->prefix++;
		return;
	}
	for (uint8_t i = 0; i < r->prefix; i++)
		bt_at_byte(bt, (uint8_t)prefix[i]);
	r->prefix = 0;
	bt_at_byte(bt, c);
}

static inline uint16_t bht_aprs_read(bht_aprs_t *r, uint8_t *data, uint16_t max)
{
	uint16_t n = r->ready_n;
	r->ready_n = 0;
	if (n > max)
		return 0;
	memcpy(data, r->ready, n);
	return n;
}

#endif
