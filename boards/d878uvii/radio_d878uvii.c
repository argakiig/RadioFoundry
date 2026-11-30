// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The AT-D878UVII uses the shared AT1846S driver on a bit-banged 3-wire bus.
//
// Receive on f: the AT1846S is programmed straight to f (reg 0x29/0x2A synthesizer words), set to RX (reg 0x30), with
// the bandwidth and mode tables applied. It demodulates FM and, in DMR mode, hands the low-frequency 4FSK baseband to
// the SCT3258 (reg 0x40 bit 0, the at1846s driver's DMR table).
//
// This bring-up image blocks transmit at the board radio interface.
//
// Declarations shared across the board live in d878uvii.h.
#include <stddef.h>
#include "board.h"
#include "config.h"
#include "d878uvii.h"
#include "rx_audio_d878uvii.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "rf/at1846s/at1846s.h"
#include "rf/rfbus/rfbus.h"
#if CONFIG_DMR
#include "modem/sct/sct_dmr.h"
#endif
#include "FreeRTOS.h"
#include "task.h"

#define UHF_FROM_HZ		300000000u
#define RF_GPIO_CONFIG		0x1Fu
#define RF_GPIO0_SHIFT		0
#define RF_GPIO4_SHIFT		8
#define RF_GPIO_LOW		2u
#define RF_GPIO_HIGH		3u
#define RF_RX_BAND_MASK		((3u << RF_GPIO0_SHIFT) | (3u << RF_GPIO4_SHIFT))

// Last live register read, exposed through the existing read-only debug memory command.
static volatile uint32_t rx_band_gpio_readback;

// ---- The AT1846S 3-wire bus: SCLK PB3, SDIO PB4 (bidirectional), SEN PB5 (active low) ----

static bool bus_data_driven;

static void bus_clk(bool v) { mcu_pin_write(PIN_RF_SCLK, v); }

static void bus_data_out(bool v)
{
	if (bus_data_driven) {
		mcu_pin_write(PIN_RF_SDIO, v);
	} else {
		mcu_pin_out(PIN_RF_SDIO, v, false);
		bus_data_driven = true;
	}
}

static void bus_data_release(void)
{
	mcu_pin_in(PIN_RF_SDIO, MCU_PULL_NONE);
	bus_data_driven = false;
}

static bool bus_data_in(void) { return mcu_pin_read(PIN_RF_SDIO); }
static void cs(bool v) { mcu_pin_write(PIN_RF_SEN, v); }

// The radio task owns the bus. Keep the bit-banged waveform together for one frame at a time.
static uint32_t bus_lock(void)
{
	vTaskSuspendAll();
	return 0;
}

static void bus_unlock(uint32_t saved)
{
	(void)saved;
	(void)xTaskResumeAll();
}

static const rfbus_3w_pins_t pins_rf = {
	.cs = cs,
	.clk = bus_clk,
	.data_out = bus_data_out,
	.data_release = bus_data_release,
	.data_in = bus_data_in,
	.delay_us = hal_delay_us,
	.crit_enter = bus_lock,
	.crit_exit = bus_unlock,
	.delay_ms = hal_delay_ms,
};
static rfbus_3w_t rf_3w;

// The at1846s_bus_t over the 3-wire bus (the rfbus read has no error path, so a bit-banged read always "succeeds").
static bool rf_write(void *ctx, uint8_t reg, uint16_t val)
{
	(void)ctx;
	rfbus_write(&rf_3w.bus, reg, val);
	return true;
}

static bool rf_read(void *ctx, uint8_t reg, uint16_t *val)
{
	(void)ctx;
	*val = rfbus_read(&rf_3w.bus, reg);
	return true;
}

static const at1846s_bus_t rf_bus = { .write = rf_write, .read = rf_read, .delay_ms = hal_delay_ms, .ctx = NULL };

static struct {
	at1846s_t rf;
	radio_mode_t mode;
	bool have_rx;
	bool transmitting;
	bool asleep;			// rx_sleep(true): the chip idle until the next set-up
	uint32_t rx_hz;
	radio_bw_t rx_bw;
	subtone_t rx_tone;
	uint32_t tx_hz;			// the last keyed frequency, FM or DMR (d878uvii_tx_hz)
	uint32_t rx_setup_ms;		// hal_millis() at the last receive set-up, 0 before any
	uint32_t rx_back_ms;		// hal_millis() at the last tx_off, 0 before any
	// DMR per-burst PA gating (TODO: the full pa_gate machinery). burst_edges counts the PD0 line changes for the
	// modem's tx end; the PA DAC is keyed once for now, not per burst.
	volatile uint32_t burst_edges;
	volatile bool burst_keyed;
	bool burst_level;
} r;

// ---- The baseband's burst line (PD0), both edges ----

#define BURST_LINE		(1u << 0)	// EXTI 0: PD0
// Above the RTOS's syscall level: the handler makes no RTOS calls
#define BURST_IRQ_PRIORITY	3

// TODO: full per-burst PA keying (pa_gate.h). This only counts edges for the modem's tx-end timing; the PA DAC is
// written once at key-up in tx() and dropped in tx_off()/rf_safe.
void MCU_EXTI0_HANDLER(void)
{
	mcu_exti_clear(BURST_LINE);
	bool burst = mcu_pin_read(PIN_DMR_TX_BURST);
	if (burst != r.burst_level) {
		r.burst_level = burst;
		r.burst_edges++;
	}
}

uint32_t d878uvii_burst_edges(void)
{
	__disable_irq();
	uint32_t n = r.burst_edges;
	__enable_irq();
	return n;
}

#if CONFIG_DMR
static void burst_init(void)
{
	mcu_pin_in(PIN_DMR_TX_BURST, MCU_PULL_UP);
	mcu_exti_route(GPIOD, 0);
	mcu_exti_disable(BURST_LINE);
	mcu_exti_both_edges(BURST_LINE);
	mcu_exti_clear(BURST_LINE);
	NVIC_SetPriority(MCU_EXTI0_IRQn, BURST_IRQ_PRIORITY);
	NVIC_EnableIRQ(MCU_EXTI0_IRQn);
}
#endif

static void burst_disarm(void)
{
	r.burst_keyed = false;
	__DSB();
	mcu_exti_disable(BURST_LINE);
	mcu_exti_clear(BURST_LINE);
}

// ---- Helpers ----

static at1846s_tone_t rf_tone(const subtone_t *t, uint16_t *value)
{
	*value = 0;
	if (t == NULL || t->value == 0) {
		return AT1846S_TONE_NONE;
	}
	*value = t->value;
	switch (t->type) {
	case TONE_CTCSS:
		return AT1846S_TONE_CTCSS;
	case TONE_DCS:
		return AT1846S_TONE_DCS;
	case TONE_DCS_INV:
		return AT1846S_TONE_DCS_INV;
	default:
		return AT1846S_TONE_NONE;
	}
}

static at1846s_bw_t rf_bw(radio_bw_t bw)
{
	return bw == RADIO_BW_25K ? AT1846S_BW_25K : AT1846S_BW_12K5;
}

// ---- PA drive (PA4 DAC) ----

static void pa_off(void)
{
	// TODO: the 878's TX/PA enable pin (the 578 uses PE6). Not in pins.h yet; the DAC to 0 drops the drive either way.
	if (mcu_dac_clocked()) {
		mcu_dac_write(0, 0);
	}
}

// ---- Receive ----


// Enter RX: PA off, the AT1846S tuned and in RX, then the modem (in DMR) starts its sync search
static void rx_setup(void)
{
	bool digital = r.mode == RADIO_MODE_DMR;
	r.asleep = false;
	pa_off();
	at1846s_set_bandwidth(&r.rf, rf_bw(r.rx_bw));
	at1846s_set_mode(&r.rf, digital ? AT1846S_MODE_DMR : AT1846S_MODE_FM);
	at1846s_set_freq(&r.rf, r.rx_hz, r.rx_hz);
	// Receiver board hypothesis: AT1846S GPIO0 selects UHF and GPIO4 selects VHF.
	bool uhf = r.rx_hz >= UHF_FROM_HZ;
	uint16_t band_gpio = ((uhf ? RF_GPIO_HIGH : RF_GPIO_LOW) << RF_GPIO0_SHIFT) |
			     ((uhf ? RF_GPIO_LOW : RF_GPIO_HIGH) << RF_GPIO4_SHIFT);
	(void)at1846s_modify(&r.rf, 0, RF_GPIO_CONFIG, (uint16_t)~RF_RX_BAND_MASK, band_gpio);
	uint16_t gpio_readback = 0;
	(void)at1846s_read(&r.rf, 0, RF_GPIO_CONFIG, &gpio_readback);
	rx_band_gpio_readback = gpio_readback;
	uint16_t value = 0;
	at1846s_tone_t tone = digital ? AT1846S_TONE_NONE : rf_tone(&r.rx_tone, &value);
	at1846s_set_rx_tone(&r.rf, tone, value);
	at1846s_set_state(&r.rf, AT1846S_STATE_RX);
	if (!digital)
		(void)at1846s_modify(&r.rf, 0, 0x44, 0xFF00u, 0x00F9u);
#if CONFIG_DMR
	if (r.mode == RADIO_MODE_FM)
		d878uvii_modem_fm_bandwidth(r.rx_bw == RADIO_BW_25K);
#endif
	r.rx_setup_ms = hal_millis() | 1u;
}

static void set_mode(radio_mode_t m)
{
	r.mode = m;
#if CONFIG_DMR
	d878uvii_modem_mode(m == RADIO_MODE_DMR);
#endif
	if (r.have_rx && !r.transmitting) {
		rx_setup();
	}
}

static bool rx(uint32_t hz, radio_bw_t bw, const subtone_t *t)
{
	if (!board_in_band(hz, false)) {
		return false;
	}
	r.rx_hz = hz;
	r.rx_bw = bw;
	r.rx_tone = t != NULL ? *t : (subtone_t){ TONE_NONE, 0 };
	r.have_rx = true;
	if (!r.transmitting) {
		rx_setup();
	}
	return true;
}

// ---- Transmit ----

static bool tx(uint32_t hz, radio_bw_t bw, uint8_t power, const subtone_t *t)
{
	(void)hz;
	(void)bw;
	(void)power;
	(void)t;
	return false;
}

#define RX_BACK_MS	150u	// side A reports no carrier for this long after a transmission (578's value)

static void tx_off(void)
{
	burst_disarm();
	r.transmitting = false;
	pa_off();
	r.rx_back_ms = hal_millis();
	if (r.have_rx) {
		rx_setup();
	}
}

uint32_t d878uvii_tx_hz(void)
{
	return r.tx_hz;
}

// ---- Status ----

extern void d878uvii_modem_carrier(bool carrier);	// modem_d878uvii.c (declaration to add to d878uvii.h)
extern bool d878uvii_modem_synced(void);		// modem_d878uvii.c

#define RX_SETTLE_MS	40u

static void status(radio_status_t *st)
{
	if (r.transmitting || !r.have_rx || r.asleep ||
	    (r.rx_back_ms != 0 && hal_millis() - r.rx_back_ms < RX_BACK_MS) ||
	    (r.rx_setup_ms != 0 && hal_millis() - r.rx_setup_ms < RX_SETTLE_MS)) {
		st->rssi_dbm = -160;
		st->noise = 127;
		st->carrier = false;
		st->tone_ok = false;
		return;
	}
	uint8_t rssi, noise;
	uint16_t flags, value;
	at1846s_tone_t type = rf_tone(&r.rx_tone, &value);
	bool read_ok = at1846s_read_signal(&r.rf, &rssi, &noise) && at1846s_read_flags(&r.rf, &flags);
	if (!read_ok) {
		st->rssi_dbm = -140;
		st->noise = 255;
		st->carrier = false;
		st->tone_ok = type == AT1846S_TONE_NONE;
		return;
	}
	// Estimate until the front end has been measured against a reference signal.
	st->rssi_dbm = r.rx_hz >= UHF_FROM_HZ ? (int16_t)(rssi - 151) : (int16_t)(-164 + rssi * 32 / 27);
	st->noise = noise;
	st->carrier = (flags & AT1846S_FLAG_SQ) != 0;
	st->tone_ok = at1846s_tone_match(flags, type);
#if CONFIG_DMR
	if (r.mode == RADIO_MODE_DMR) {
		d878uvii_modem_carrier(st->carrier);
	}
#endif
}

// ---- Audio ----

static bool speaker_requested, volume_nonzero;

static void write_pa7(bool on) { mcu_pin_write(PIN_SPK_ENABLE, on); }
static void write_pe0(bool on) { mcu_pin_write(PIN_SPK_ROUTE, on); }

static void audio(bool on)
{
	taskENTER_CRITICAL();
	speaker_requested = on;
	d878_speaker_gate_write(speaker_requested, volume_nonzero, write_pa7, write_pe0);
	taskEXIT_CRITICAL();
}

static void volume(uint8_t percent)
{
	taskENTER_CRITICAL();
	volume_nonzero = percent != 0;
	d878_speaker_gate_write(speaker_requested, volume_nonzero, write_pa7, write_pe0);
	taskEXIT_CRITICAL();
#if CONFIG_DMR
	d878uvii_modem_volume(percent);
#endif
}

// ---- Power saving ----

static void rx_sleep(bool sleep)
{
	if (r.transmitting || !r.have_rx || sleep == r.asleep) {
		return;
	}
	if (sleep) {
		at1846s_set_state(&r.rf, AT1846S_STATE_IDLE);
		r.asleep = true;
	} else {
		rx_setup();
	}
}

// ---- Init ----

static void init(void)
{
	mcu_dac_init(0);
	pa_off();
	mcu_pin_out(PIN_SPK_ENABLE, false, false);
	mcu_pin_out(PIN_SPK_ROUTE, false, false);

	d878uvii_bus_init();

	at1846s_attach(&r.rf, &rf_bus);
	at1846s_init(&r.rf);
	at1846s_init_finish(&r.rf);
	at1846s_set_mode(&r.rf, AT1846S_MODE_FM);
	at1846s_set_bandwidth(&r.rf, AT1846S_BW_12K5);
	r.mode = RADIO_MODE_FM;
#if CONFIG_DMR
	burst_init();
#endif
}

// Every RF/bus enable deselected and the transmitter off, before anything else uses the bus (board_init)
void d878uvii_bus_init(void)
{
	mcu_pin_out(PIN_RF_SCLK, false, false);
	bus_data_release();
	mcu_pin_out(PIN_RF_SEN, true, false);
	rfbus_3w_attach(&rf_3w, &pins_rf);
	// The chip off, so a reset while transmitting starts cold: select page 0, write the OFF state
	rfbus_write(&rf_3w.bus, 0x7F, 0);
	rfbus_write(&rf_3w.bus, 0x30, at1846s_state_value(AT1846S_BW_12K5, AT1846S_STATE_OFF));
}

// board_rf_safe's part: the PA DAC at 0 and the TX enable low. Plain register writes only.
void d878uvii_rf_safe(void)
{
#if CONFIG_DMR
	r.burst_keyed = false;	// a burst edge after this only switches off
	mcu_exti_disable(BURST_LINE);
#endif
	// TODO: the 878's TX/PA enable pin (the 578's PE6) is not in pins.h; drop the PA drive DAC regardless.
	if (mcu_dac_clocked()) {
		mcu_dac_write(0, 0);
	}
}

const hal_radio_t d878uvii_radio = {
	.init = init,
	.set_mode = set_mode,
	.rx = rx,
	.tx = tx,
	.tx_off = tx_off,
	.status = status,
	.audio = audio,
	.volume = volume,
	.rx_sleep = rx_sleep,
	// Tone routing and calibrated transmit are pending bench measurements.
};
