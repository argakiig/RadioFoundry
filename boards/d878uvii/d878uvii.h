// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII board interfaces and storage layout. See docs/spec/hardware-d878uvii.md.
#ifndef D878UVII_H
#define D878UVII_H

#include <stdint.h>
#include <stdbool.h>
#include "board.h"
#include "config.h"

extern const hal_display_t d878uvii_display;
extern const hal_input_t d878uvii_input;
extern const hal_power_t d878uvii_power;
extern const hal_radio_t d878uvii_radio;

// Key bits decoded from the scanned keypad and side buttons (keypad_d878uvii.h).
enum {
	KEY_PTT,
	KEY_MENU, KEY_EXIT, KEY_VFO_MR, KEY_AB,
	KEY_PF1, KEY_PF2, KEY_PF3,
	KEY_0, KEY_1, KEY_2, KEY_3, KEY_4,
	KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
	KEY_STAR, KEY_HASH,
	KEY_UP, KEY_DOWN,
	KEY_COUNT
};
_Static_assert(KEY_COUNT <= 32, "the key scan is a 32-bit mask");

// LCD backlight, 0..100 %
void d878uvii_backlight(uint8_t percent);
// The LCD data bus (PE7-PE14) is shared with the keypad matrix (display_d878uvii.c owns the lock)
void d878uvii_lcdbus_lock(void);
void d878uvii_lcdbus_unlock(void);
// Every RF/bus enable deselected and the transmitter off, before anything else uses the bus
void d878uvii_bus_init(void);
// board_rf_safe's part: the PA DAC at 0 and the TX enable low
void d878uvii_rf_safe(void);

// --- Radio (radio_d878uvii.c) ---
// The frequency the RF chip was last keyed on, FM or DMR (0 before any)
uint32_t d878uvii_tx_hz(void);
// The DMR burst line's (PD0) level changes seen while keyed, for the modem's burst_edges
uint32_t d878uvii_burst_edges(void);

// --- SPI NAND (nand_d878uvii.c) ---
// Write ranges used by the audited settings and storage builds. The factory-side audit ends at block 1791.
// Factory calibration is read from blocks 379–380. See docs/spec/hardware-d878uvii.md.
#define D878UVII_NAND_RFOUNDRY_FIRST	2016u
#define D878UVII_NAND_RFOUNDRY_BLOCKS	32u
#define D878UVII_NAND_IDDB_FIRST		1792u
#define D878UVII_NAND_IDDB_BLOCKS		224u
#define D878UVII_NAND_IDDB_LOGICAL		192u	// logical blocks: 24 MB
bool d878uvii_nand_init(void);
bool d878uvii_nand_ready(void);
uint16_t d878uvii_nand_id(void);
bool d878uvii_nand_writes_enabled(void);
#if D878_NAND_AUDIT
void d878uvii_nand_audit(char *buf, uint8_t len);
#endif
bool d878uvii_nand_read(uint32_t addr, void *buf, uint32_t len);
void d878uvii_nand_lock(void);
void d878uvii_nand_unlock(void);
#if CONFIG_NAND_STORAGE
#include "flash/nand_sectors/nand_sectors.h"
#include "flash/nand_blocks/nand_blocks.h"
#include "hal_flash.h"
extern hal_flash_t d878uvii_flash;
bool d878uvii_flash_init(void);
extern const nand_dev_t d878uvii_nand_dev;	// the sectors' range
extern const nand_dev_t d878uvii_nand_iddb_dev;	// the ID database's range
#endif

// --- GPS (gps_d878uvii.c) ---
void d878uvii_gps_init(void);
void d878uvii_gps_power(bool on);

// --- DMR baseband (modem_d878uvii.c) ---
// Boot the SCT3258 from the codec slot and start the modem task. False: no block or no answer, FM only.
void d878uvii_air_setup(void (*lock)(void), void (*unlock)(void));
bool d878uvii_modem_init(void);
bool d878uvii_modem_booting(void);	// board_t.boot_busy
const char *d878uvii_modem_codec(void);	// board_t.modem_codec
uint8_t d878uvii_modem_boot_result(void);	// sct_boot_result_t, for the diagnostics page
void d878uvii_modem_volume(uint8_t percent);
void d878uvii_modem_mode(bool digital);
uint8_t d878uvii_modem_vocoder(void);
void d878uvii_modem_fm_bandwidth(bool wide);
uint32_t d878uvii_modem_rx_config(void);	// last acknowledged mode byte above the 16-bit gain
void d878uvii_modem_carrier(bool carrier);	// side A's carrier in DMR (CARRIER_READY)
bool d878uvii_modem_synced(void);	// the baseband has DMR sync

// --- Bluetooth/APRS daughter board (bt_d878uvii.c), with CONFIG_BT_PTT ---
#if CONFIG_BT_PTT
void d878uvii_bt_init(void);
uint32_t d878uvii_bt_scan(void);
void d878uvii_bht_diag(char *buf, uint8_t len);
#if CONFIG_APRS_RX
#include "hal_afsk.h"
extern const hal_afsk_t d878uvii_bht_afsk;
#endif
#endif

// Diagnostics page lines (diag_d878uvii.c)
bool d878uvii_diag_line(uint8_t i, char *buf, uint8_t len);
void d878uvii_diag_reset(void);

#endif
