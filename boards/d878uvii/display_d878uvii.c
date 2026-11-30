// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII display: 1.77" 160x128 ST7735S-class TFT on an 8-bit 8080 bus driven by GPIO: data on PE7-PE14
// (bit 0 on PE7), RS/D/C on PB10, RESET on PB11, CS on PB12, WR on PB13 (active low), RD on PE15 (held high).
// This is the handheld (868/878) pin order, which differs from the D578UV's (PB10 = WR, PB11 = RS, PB12 = RESET,
// PB13 = CS): use pins.h here, not the mobile's ordering.
//
// The data lines are also the keypad's drive lines (input_d878uvii.c). Every bus session takes d878uvii_lcdbus_lock()
// and parks the lines high (the keypad's idle: no row driven) before it releases, so the key scan can drive them
// between LCD writes. The lock is defined in this file (declared in d878uvii.h).
#include "d878uvii.h"
#include "config.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "display/st7735/st7735.h"
#include "FreeRTOS.h"
#include "semphr.h"

#define LCD_W		160u
#define LCD_H		128u

static bool ready;
static SemaphoreHandle_t bus_mutex;

// The shared data/keypad bus lock. The mutex is created in init() (single-threaded, before any key scan or UI flush
// can run), so it needs no board.c support; the NULL guard makes a lock taken before init a no-op. Recursive, and only
// this file and input_d878uvii.c contend, so the modem and radio tasks keep running across a long row flush (unlike a
// scheduler-wide suspend).
void d878uvii_lcdbus_lock(void)
{
	if (bus_mutex != NULL) {
		xSemaphoreTakeRecursive(bus_mutex, portMAX_DELAY);
	}
}

void d878uvii_lcdbus_unlock(void)
{
	if (bus_mutex != NULL) {
		xSemaphoreGiveRecursive(bus_mutex);
	}
}

// One byte: the data lines in one store (set and clear at once), then WR low and high. The panel takes the byte on
// WR's rising edge; WR low is held for two stores, above the 15 ns minimum at 120 MHz, and the whole cycle stays over
// the 66 ns write cycle (the same clock and controller as the D578UV, whose timing this copies).
static inline void put_byte(uint8_t v)
{
	mcu_port_put(LCD_DATA_PORT, (uint16_t)(v << LCD_DATA_SHIFT), (uint16_t)((uint8_t)~v << LCD_DATA_SHIFT));
	mcu_pin_write(PIN_LCD_WR, false);
	mcu_pin_write(PIN_LCD_WR, false);
	mcu_pin_write(PIN_LCD_WR, true);
	mcu_pin_write(PIN_LCD_WR, true);
}

static void bus_begin(void)
{
	d878uvii_lcdbus_lock();
	// Take the shared lines back from the key scan (they stay push-pull outputs; this is belt-and-braces so a future
	// change that parks them as inputs can't break the display). PE1 (a sense line) and PE15 (RD) are not in the mask.
	mcu_pin_out(LCD_DATA_PORT, LCD_DATA_MASK, false, false);
	mcu_pin_write(PIN_LCD_CS, false);
}

static void bus_end(void)
{
	mcu_pin_write(PIN_LCD_CS, true);
	// Park the shared lines high = the keypad's idle (active-low scan drives one line low at a time), so the next key
	// scan starts from a known state
	mcu_port_put(LCD_DATA_PORT, LCD_DATA_MASK, 0);
	d878uvii_lcdbus_unlock();
}

static void bus_cmd(uint8_t c)
{
	mcu_pin_write(PIN_LCD_RS, false);
	put_byte(c);
	mcu_pin_write(PIN_LCD_RS, true);
}

static void bus_data(const uint8_t *d, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++) {
		put_byte(d[i]);
	}
}

static void bus_pixels(const uint16_t *px, uint32_t n, bool swap_rb)
{
	for (uint32_t i = 0; i < n; i++) {
		uint16_t v = px[i];
		if (swap_rb) {
			v = (uint16_t)((v & 0x07E0) | (v >> 11) | (v << 11));
		}
		put_byte((uint8_t)(v >> 8));
		put_byte((uint8_t)v);
	}
}

static void bus_reset(bool level)
{
	mcu_pin_write(PIN_LCD_RESET, level);
}

static const st7735_bus_t bus = {
	.begin = bus_begin,
	.end = bus_end,
	.cmd = bus_cmd,
	.data = bus_data,
	.pixels = bus_pixels,
	.reset = bus_reset,
	.delay_ms = hal_delay_ms,
};

// Rotate the initial landscape output 180 degrees: the previous 0xC8 correction rendered upside down on the radio.
// Color order and offsets still need confirmation.
static const st7735_t panel = {
	.bus = &bus,
	.type = 0,
	.madctl_xor = 0x08,
	.width = LCD_W,
	.height = LCD_H,
};

static void init(void)
{
	bus_mutex = xSemaphoreCreateRecursiveMutex();
	mcu_pin_out(PIN_LCD_CS, true, false);
	mcu_pin_out(PIN_LCD_RS, true, false);
	mcu_pin_out(PIN_LCD_WR, true, false);
	mcu_pin_out(PIN_LCD_RESET, true, false);
	mcu_pin_out(PIN_LCD_RD, true, false);
	mcu_pin_out(LCD_DATA_PORT, LCD_DATA_MASK, false, false);
	st7735_init(&panel);
	ready = true;
}

static void flush(const void *fb, const uint16_t *palette, uint16_t y0, uint16_t y1)
{
	if (ready) {
		st7735_write_rows_indexed(&panel, (const uint8_t *)fb, palette, y0, y1);
	}
}

// The backlight is active high on PB0; dimming remains unverified.
void d878uvii_backlight(uint8_t percent)
{
	mcu_pin_out(PIN_LCD_BL, percent > 0, false);
}

static void set_backlight(uint8_t percent)
{
	d878uvii_backlight(percent);
}

const hal_display_t d878uvii_display = {
	.width = LCD_W,
	.height = LCD_H,
	.bpp = 4,
	.inset_top = CONFIG_DISPLAY_INSET_TOP,
	.inset_bottom = CONFIG_DISPLAY_INSET_BOTTOM,
	.inset_left = CONFIG_DISPLAY_INSET_LEFT,
	.inset_right = CONFIG_DISPLAY_INSET_RIGHT,
	.init = init,
	.flush_indexed = flush,
	.set_backlight = set_backlight,
};
