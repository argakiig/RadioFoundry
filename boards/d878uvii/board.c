// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AnyTone AT-D878UVII Plus: board descriptor, clocks, key map. Scaffold: bands and power
// levels are placeholders pending on-radio confirmation.
#include "board.h"
#include "config.h"
#include "d878uvii.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#if CONFIG_AIR
#include "air/air_tap.h"
#endif
#if CONFIG_USB
#include "usb/usb_device.h"
#endif
#if CONFIG_DMR
#include "modem/sct/sct_dmr.h"
#endif
#if CONFIG_GPS
#include "gps_uart/gps_uart.h"
#endif

static const band_t bands[] = {
	{ 136000000, 174000000, true },
	{ 400000000, 480000000, true },
};

// Power levels, lowest first (the 878UVII Plus is a ~6 W handheld; confirm on a wattmeter)
static const char *const power_names[] = { "1W", "2.5W", "5W", "6W" };

// The 878UVII keys: keypad, upper/lower side keys (PF1/PF2), teal top key (PF3), PTT, encoder.
// Defaults follow the DMR handheld conventions; reassignable in Settings > Keys.
static const keymap_entry_t keymap[] = {
	{ KEY_PTT,    ACT_PTT,        ACT_PTT,        true,  false, 0 },
	{ KEY_MENU,   ACT_SELECT,     ACT_QUICK,      false, false, 0 },
	{ KEY_EXIT,   ACT_BACK,       ACT_BACK,       false, false, 0 },
	{ KEY_UP,     ACT_NAV_UP,     ACT_NAV_UP,     false, true,  0 },
	{ KEY_DOWN,   ACT_NAV_DOWN,   ACT_NAV_DOWN,   false, true,  0 },
	{ KEY_VFO_MR, ACT_VFO_TOGGLE, ACT_COPY_VFO,   false, false, 0 },
	{ KEY_AB,     ACT_AB,         ACT_DUAL_WATCH, false, false, 0 },
	{ KEY_PF1,    ACT_USER_1,     ACT_USER_1,     false, false, 0 },
	{ KEY_PF2,    ACT_USER_2,     ACT_USER_2,     false, false, 0 },
	{ KEY_PF3,    ACT_MONITOR,    ACT_MONITOR,    true,  false, 0 },
	{ KEY_0,      ACT_DIGIT_0,    ACT_DIGIT_0,    false, false, '0' },
	{ KEY_1,      ACT_DIGIT_1,    ACT_DIGIT_1,    false, false, '1' },
	{ KEY_2,      ACT_DIGIT_2,    ACT_DIGIT_2,    false, false, '2' },
	{ KEY_3,      ACT_DIGIT_3,    ACT_DIGIT_3,    false, false, '3' },
	{ KEY_4,      ACT_DIGIT_4,    ACT_DIGIT_4,    false, false, '4' },
	{ KEY_5,      ACT_DIGIT_5,    ACT_DIGIT_5,    false, false, '5' },
	{ KEY_6,      ACT_DIGIT_6,    ACT_DIGIT_6,    false, false, '6' },
	{ KEY_7,      ACT_DIGIT_7,    ACT_DIGIT_7,    false, false, '7' },
	{ KEY_8,      ACT_DIGIT_8,    ACT_DIGIT_8,    false, false, '8' },
	{ KEY_9,      ACT_DIGIT_9,    ACT_DIGIT_9,    false, false, '9' },
	{ KEY_STAR,   ACT_QUICK,      ACT_QUICK,      false, false, '*' },
	{ KEY_HASH,   ACT_CONTEXT,    ACT_CONTEXT,    false, false, '#' },
};

static const uint8_t side_keys[] = { KEY_PF1, KEY_PF2, KEY_PF3 };
static const char *const side_key_names[] = { "PF1", "PF2", "PF3" };

const board_t board = {
	.name = "AT-D878UVII",
#if CONFIG_AIR
	.air = &air_tap,
#endif
#if CONFIG_DMR
	.caps = CAP_ENCODER | CAP_KEYPAD | CAP_LED_RGB | CAP_DMR | CAP_MODEM_VOICE | (CONFIG_GPS ? CAP_GPS : 0) |
		(CONFIG_BCAST_FM ? CAP_BCAST_FM : 0),
	.dmr = &sct_dmr_modem,	// start() fails until the baseband has booted: FM only without the boot block
	.modem_codec = d878uvii_modem_codec,
	.boot_busy = d878uvii_modem_booting,
#else
	.caps = CAP_ENCODER | CAP_KEYPAD | CAP_LED_RGB | (CONFIG_GPS ? CAP_GPS : 0) | (CONFIG_BCAST_FM ? CAP_BCAST_FM : 0),
#endif
#if CONFIG_GPS
	.gps = &mcu_gps,
#endif
	.bands = bands,
	.band_count = sizeof(bands) / sizeof(bands[0]),
	.power_count = sizeof(power_names) / sizeof(power_names[0]),
	.power_names = power_names,
	.power_default = 0,
	.display = &d878uvii_display,
	.input = &d878uvii_input,
	.keymap = keymap,
	.keymap_len = sizeof(keymap) / sizeof(keymap[0]),
	.side_keys = side_keys,
	.side_key_names = side_key_names,
	.side_key_count = sizeof(side_keys),
	.radio = &d878uvii_radio,
#if CONFIG_BT_PTT && CONFIG_APRS_RX
	.afsk = &d878uvii_bht_afsk,
#endif
	.power = &d878uvii_power,
#if CONFIG_USB
	.host_port = &usb_cdc_stream,
#endif
	.system = &mcu_system,
#if CONFIG_NAND_STORAGE
	.flash = &d878uvii_flash,
#endif
#if CONFIG_DIAG
	.diag_line = d878uvii_diag_line,
	.diag_reset = d878uvii_diag_reset,
#endif
};

// The 12 MHz crystal to 120 MHz
#define CRYSTAL_HZ	12000000u
#define CORE_HZ		120000000u

// Transmitter off (radio_d878uvii.c)
void board_rf_safe(void)
{
	d878uvii_rf_safe();
}

void board_early_init(void)
{
	mcu_clock_init(CRYSTAL_HZ, CORE_HZ);
	// PA15, PB3 and PB4 are the NAND's MISO and the RF bus: free them from JTAG, keep SWD
	mcu_jtag_release();
}

void board_init(void)
{
	d878uvii_power.init();
	d878uvii_bus_init();
	d878uvii_nand_init();
#if CONFIG_NAND_STORAGE
	d878uvii_flash.init();
#endif
#if CONFIG_DMR
	d878uvii_modem_init();
#endif
#if CONFIG_GPS
	d878uvii_gps_init();
#endif
}
