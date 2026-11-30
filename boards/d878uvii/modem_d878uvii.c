// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII DMR baseband: the SCT3258 on its 8-bit host port (HPI), bit-banged on GPIO, and the SCT driver
// (drivers/modem/sct) on top. The boot block comes from the codec slot the flashing tool fills from the user's own
// stock file; without it the radio runs FM only.
//
// Adapted from boards/d578uv/modem_d578uv.c (same SCT3258, same host port), but for the handheld's pin set:
//   data PD8-PD15 (bit 0 on PD8), HCSN PD2, HWRN PD3, HRDN PD4, HOBIB PD5 (input, data waiting), RSTN PD6,
//   supply enable PA8, PC6 (high in the reset sequence), PIO1 strap PC12.
// The 578 drives PD1, PD7 and PC7 low in its reset sequence; the 878's pins.h has none of those (their role on this
// board is unknown / not wired), so the reset sequence below leaves them alone. This is inferred, not verified.
//
// Declarations shared across the board live in d878uvii.h.
#include <stddef.h>
#include <string.h>
#include "d878uvii.h"
#include "rx_audio_d878uvii.h"
#include "config.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#if CONFIG_AIR
#include "air/air_tap.h"
#endif
#include "modem/sct/sct_host.h"
#include "modem/sct/sct_dmr.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#if CONFIG_DMR

// The SCT poll can enter the shared modem playback path before returning to its RX loop.
#if CONFIG_AIR
#define MODEM_TASK_STACK	576
#else
#define MODEM_TASK_STACK	416
#endif
#define MODEM_TASK_PRIORITY	(configMAX_PRIORITIES - 2)
#define MODEM_POLL_MS		2
// The chip answers about 2.15 s after the boot block (measured at HOBIB on a radio): 2 s gave up just before it
#define BOOT_TIMEOUT_MS		5000
#define BOOT_POLL_MS		10
// CRC-32 (zlib) of the 2048-byte boot block the 878's stock image holds. Derived from the 878 stock file's boot block:
// the D878UVII V4.00 and BTECH DMR-6X2 PRO V1.21a images carry the *same* block as the 578 (SHA-256 743515b9... /
// CRC 0x024F600A), found by its prefix 44 8a 09 20 f8 30 15 a6 at a build-specific offset. The slot holds it; this CRC
// only matches once the flashing tool has merged the block, so the radio stays FM-only until then.
#define BOOT_BLOCK_CRC32	0x024F600Au

extern const uint8_t __codec_slot[];

// Select the TLV320AIC3204 and analog vocoder before configuring FM receive.
#define VOICE_CODEC		1
#define VOCODER_ANALOG		16
#define VOCODER_AMBE		4
#define DMR_RX_GAIN_MAX		0x0546u
#define ANALOG_CONFIG_FIELD	0x3C
#define RX_GAIN_REPLY_MS	200u
// Calibration block. Confirmed against the 878's own V4.00 image: primary copy at 0x02F60000 (block 379), fallback at
// 0x02F80000 (block 380) — the same addresses the 578 uses. The per-field offsets below are the 578's and still need
// re-deriving for the 878 (its vendor reads other sub-offsets, e.g. 0x80/0xA0/0xC0/0xE0 and 0x200..0x400).
#define CAL_A			0x02F60000u
#define CAL_B			0x02F80000u
#define CAL_MARKS		0x1FFF8u
#define CAL_AUDIO		0x0D2u
#define CAL_SPK			7	// 0x0D9, from CAL_AUDIO
#define CAL_MIC			9	// 0x0DB
#define CAL_OFFSET		0x140u
// No calibration: factory defaults (0x0D7-0x0D8, a demodulator gain, goes unused: 0 is sent). Inherited from the 578.
static const uint8_t cal_audio_default[11] = {
	0x08, 0x04, 0x14, 0x14, 0x00, 0x00, 0x00, 0x05, 0x46, 0x07, 0xD0,
};
static const uint8_t cal_offset_default[8] = { 0x00, 0x82, 0x02, 0xD0, 0x02, 0xD0, 0x02, 0xD0 };
// The middle of five microphone gain steps
#define MIC_GAIN		0x20

static volatile bool boot_done;		// the boot has ended, either way (modem_task)
static bool booted;
static sct_boot_result_t boot_result = SCT_BOOT_SILENT;
static SemaphoreHandle_t lock;
static sct_rx_t rx;
static volatile uint8_t volume_wanted;
static volatile uint8_t rx_mode_wanted = D878_RX_MODE_WIDE;
static volatile bool digital_wanted;
static volatile uint8_t active_vocoder;
static volatile uint32_t rx_config_acked = UINT32_MAX;
static uint32_t rx_config_sent;
static uint32_t rx_config_deadline;
static uint8_t rx_field_sent;
static bool rx_config_pending;

// The bus has no wait line: about 1 us inside each strobe. Strobes of about 30 ns got no answer on a radio (578)
#define STROBE_US		1u
#define RESET_RUN_MS		100u	// after RSTN goes high, before the boot block
#define SUPPLY_OFF_MS		300u	// supply and lines held low before the power-up
static inline void settle(void)
{
	hal_delay_us(STROBE_US);
}

// PD8-PD15: outputs only while a write runs; between writes inputs with pull-up
static void data_dir(bool out)
{
	if (out) {
		mcu_port_high_byte_dir(HPI_DATA_PORT, true);
	} else {
		mcu_port_high_byte_pullup(HPI_DATA_PORT);
	}
}

// A write: CS low once for the whole transfer; per byte WR low, then the data, then WR high
// (the chip latches on WR's rise, inferred). No handshake: the boot block's 2048 bytes go out back to back
static bool hpi_write(const uint8_t *buf, uint16_t len, void *ctx)
{
	(void)ctx;
	data_dir(true);
	mcu_pin_write(PIN_HPI_CS, false);
	for (uint16_t i = 0; i < len; i++) {
		uint8_t v = buf[i];

		mcu_pin_write(PIN_HPI_WR, false);
		settle();
		mcu_port_put(HPI_DATA_PORT, (uint16_t)(v << HPI_DATA_SHIFT), (uint16_t)((uint8_t)~v << HPI_DATA_SHIFT));
		settle();
		mcu_pin_write(PIN_HPI_WR, true);
		settle();
	}
	mcu_pin_write(PIN_HPI_CS, true);
	data_dir(false);
	return true;
}

static uint8_t read_byte(void)
{
	mcu_pin_write(PIN_HPI_CS, false);
	mcu_pin_write(PIN_HPI_RD, false);
	settle();
	uint8_t v = (uint8_t)(mcu_port_read(HPI_DATA_PORT) >> HPI_DATA_SHIFT);

	mcu_pin_write(PIN_HPI_RD, true);
	mcu_pin_write(PIN_HPI_CS, true);
	settle();
	return v;
}

// HOBIB low: the chip has a word waiting. Whole words only (16-bit mode)
static uint16_t hpi_read(uint8_t *buf, uint16_t max, void *ctx)
{
	(void)ctx;
	uint16_t n = 0;

	while (n + 2 <= max && !mcu_pin_read(PIN_HPI_HOBI)) {
		buf[n++] = read_byte();
		buf[n++] = read_byte();
	}
	return n;
}

// The power-up: supply on, strobes idle high, PIO1 driven low (the Intel bus strap), RSTN high 100 ms, low 500 ms (the
// reset), then high again: the chip runs and latches PIO1 (measured on a radio: left low, it never answered). Unlike the
// 578, the 878 has no PD1/PD7/PC7 strap pins to hold (inferred: they are absent from pins.h).
static void hpi_reset(void *ctx)
{
	(void)ctx;
	// Off first: supply low and every line low, so the chip powers up from cold even after a warm reset of the MCU
	// (the GPIO reset state floats the supply enable and may leave it on)
	mcu_pin_out(PIN_SCT_ENABLE, false, false);
	mcu_pin_out(PIN_HPI_CS, false, false);
	mcu_pin_out(PIN_HPI_WR, false, false);
	mcu_pin_out(PIN_HPI_RD, false, false);
	mcu_pin_out(PIN_HPI_RESET, false, false);
	mcu_pin_out(PIN_SCT_PIO1, false, false);
	mcu_pin_out(PIN_SCT_PC6, false, false);
	data_dir(true);
	mcu_port_put(HPI_DATA_PORT, 0, (uint16_t)(0xFFu << HPI_DATA_SHIFT));
	hal_delay_ms(SUPPLY_OFF_MS);
	data_dir(false);
	mcu_pin_out(PIN_SCT_ENABLE, true, false);
	mcu_pin_out(PIN_HPI_CS, true, false);
	mcu_pin_out(PIN_HPI_WR, true, false);
	mcu_pin_out(PIN_HPI_RD, true, false);
	mcu_pin_out(PIN_SCT_PIO1, false, false);	// the strap: driven low through RSTN's rise selects the Intel bus
	mcu_pin_out(PIN_SCT_PC6, true, false);
	mcu_pin_in(PIN_HPI_HOBI, MCU_PULL_UP);	// an undriven line reads idle, not "a word waiting"
	data_dir(false);
	hal_delay_ms(100);
	mcu_pin_out(PIN_HPI_RESET, true, false);
	hal_delay_ms(100);
	mcu_pin_write(PIN_HPI_RESET, false);
	hal_delay_ms(500);
	mcu_pin_write(PIN_HPI_RESET, true);
	// The chip has latched PIO1: released to the pull-down after the rise; a pull-down alone loses to the chip's
	// side and the strap read Motorola (measured on a radio: no answer)
	mcu_pin_in(PIN_SCT_PIO1, MCU_PULL_DOWN);
	// The chip's ROM gets time to start before the boot block
	hal_delay_ms(RESET_RUN_MS);
}

static uint32_t crc32(const uint8_t *p, uint32_t len)
{
	uint32_t crc = 0xFFFFFFFFu;

	while (len-- != 0) {
		crc ^= *p++;
		for (int b = 0; b < 8; b++)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

#define CODEC_HPL		3	// the headphone driver's write in codec_writes

// Codec bypass writes for the measured FM receive profile.
static sct_codec_write_t codec_writes[] = {
	{ 1, 0x12, 0 },			// level from calibration
	{ 1, 0x13, 0 },			// level from calibration
	{ 1, 0x3C, 0x1C },		// +14 dB right PGA
	{ 1, 0x10, 0x0B },		// +11 dB HPL (CODEC_HPL)
	{ 1, 0x34, 0x00 },		// disconnect the internal left microphone input
	{ 0, 0x56, MIC_GAIN },		// left ADC AGC disabled
	{ 0, 0x58, MIC_GAIN },
	{ 0, 0x41, 0x20 },		// +16 dB left DAC
	{ 0, 0x40, 0x04 },		// independent left DAC, right DAC muted
	{ 0, 0x52, 0x00 },		// ADCs unmuted
};

// The digital mode speaker and microphone gains (Q16.11, 2048 = 0 dB), from calibration
static uint8_t spk_gain[2];
static uint8_t mic_gain[2];

// The modulator's gain, by band. TODO: these are the 578's measured values for its QA4818 path; the 878's AT1846S takes
// the baseband with its own TX deviation, so these must be remeasured (and the SCT_F_MOD_GAIN the chip wants may
// differ). Kept as a placeholder so the per-band tx_fields structure is in place.
static const uint8_t mod_gain_uhf[2] = { 0x0C, 0x60 };
static const uint8_t mod_gain_vhf[2] = { 0x24, 0x75 };

// MODOUT_CONFIG: byte 0 the delay of LOR against LOL in 10.4 us steps, signed; bytes 1-4 fixed (578; unverified here).
static const uint8_t modout_config[5] = { 0xEB, 0x10, 0x00, 0x00, 0x00 };

static const sct_field_t tx_uhf[] = {
	{ SCT_F_MOD_GAIN, sizeof(mod_gain_uhf), mod_gain_uhf },
	{ SCT_F_MODOUT_CONFIG, sizeof(modout_config), modout_config },
};
static const sct_field_t tx_vhf[] = {
	{ SCT_F_MOD_GAIN, sizeof(mod_gain_vhf), mod_gain_vhf },
	{ SCT_F_MODOUT_CONFIG, sizeof(modout_config), modout_config },
};

extern uint32_t d878uvii_tx_hz(void);		// radio_d878uvii.c (declaration to add to d878uvii.h)
extern uint32_t d878uvii_burst_edges(void);	// radio_d878uvii.c (declaration to add to d878uvii.h)

static uint8_t port_tx_fields(const sct_field_t **fields, void *ctx)
{
	(void)ctx;
	// The core keys the RF chips before the modem's transmission begins, so the TX frequency is this one's
	*fields = d878uvii_tx_hz() >= 300000000u ? tx_uhf : tx_vhf;
	return sizeof(tx_uhf) / sizeof(tx_uhf[0]);
}

static const uint8_t analog_process[] = { 0x80 };
static const uint8_t analog_demod_gain[] = { 0x08, 0x00 };
static const uint8_t analog_config[] = {
	D878_RX_MODE_WIDE, 0x08, 0, 0x10, 0, 0x10, 0, 0x10, 0, 0, 0,
};
static const uint8_t analog_work_rx[] = { 1, 0, 0 };
static const uint8_t analog_carrier_ready[] = { 1 };

static const sct_field_t voice_fields[] = {
	{ SCT_F_DIGI_SPK_GAIN, sizeof(spk_gain), spk_gain },
	{ SCT_F_DIGI_MIC_GAIN, sizeof(mic_gain), mic_gain },
	{ SCT_F_PROCESS_MODE, sizeof(analog_process), analog_process },
	{ SCT_F_DEMOD_GAIN, sizeof(analog_demod_gain), analog_demod_gain },
	{ ANALOG_CONFIG_FIELD, sizeof(analog_config), analog_config },
	{ SCT_F_WORK_MODE, sizeof(analog_work_rx), analog_work_rx },
	{ SCT_F_CARRIER_READY, sizeof(analog_carrier_ready), analog_carrier_ready },
};

static const sct_voice_t fm_voice = {
	.codec = VOICE_CODEC,
	.vocoder = VOCODER_ANALOG,
	.fields = voice_fields,
	.field_count = sizeof(voice_fields) / sizeof(voice_fields[0]),
	.codec_writes = codec_writes,
	.codec_count = sizeof(codec_writes) / sizeof(codec_writes[0]),
};

static const uint8_t muted_dmr_gain[] = { 0, 0 };
static const sct_field_t dmr_voice_fields[] = {
	{ SCT_F_DIGI_SPK_GAIN, sizeof(muted_dmr_gain), muted_dmr_gain },
};
static const sct_codec_write_t dmr_codec_writes[] = {
	{ 0, 0x41, 0x00 },		// digital playback starts at unity DAC gain
};
static const sct_voice_t dmr_voice = {
	.vocoder = VOCODER_AMBE,
	.fields = dmr_voice_fields,
	.field_count = sizeof(dmr_voice_fields) / sizeof(dmr_voice_fields[0]),
	.codec_writes = dmr_codec_writes,
	.codec_count = sizeof(dmr_codec_writes) / sizeof(dmr_codec_writes[0]),
};

static bool cal_current(uint32_t base)
{
	uint8_t m[8];

	if (!d878uvii_nand_read(base + CAL_MARKS, m, sizeof(m)))
		return false;
	bool superseded = m[0] == 0xAA && m[1] == 0xAA && m[2] == 0x55 && m[3] == 0x55;
	bool written = m[4] == 0x55 && m[5] == 0x55 && m[6] == 0xAA && m[7] == 0xAA;

	return written && !superseded;
}

// The rest of the DMR start but MODOUT_CONFIG (in tx_fields): DMR_OFFSET from calibration, the squelch's fixed levels
// and the demodulator's auto calibration. Inherited from the 578; TODO: confirm the 878's SQ_LEVEL thresholds.
static uint8_t dmr_offset[8];
static const uint8_t sq_level[12] = { 0x00, 0x02, 0x00, 0x3C, 0x17, 0x70, 0x15, 0x7C, 0x17, 0x70, 0x15, 0x7C };
static const uint8_t demod_gain[2] = { 0x00, 0x00 };

static const sct_field_t start_fields[] = {
	{ SCT_F_DMR_OFFSET, sizeof(dmr_offset), dmr_offset },
	{ SCT_F_SQ_LEVEL, sizeof(sq_level), sq_level },
	{ SCT_F_DEMOD_GAIN, sizeof(demod_gain), demod_gain },
};

// The codec's DAC on processing block PRB_P17 (page 0 register 60): interpolation filter C, 13 samples of delay
static const sct_codec_write_t codec_start[] = { { 0, 0x3C, 17 } };

// The headphone driver muted while transmitting; codec_writes[CODEC_HPL] restores it
static const sct_codec_write_t hpl_mute = { 1, 0x10, 0x40 };

// The ADC muted once the call is ending, left and right (TLV320AIC3204 page 0 register 82, bits 7 and 3)
static const sct_codec_write_t mic_off = { 0, 0x52, 0x88 };
static const sct_codec_write_t mic_on = { 0, 0x52, 0x00 };

// Preserve the two calibrated line levels, the digital mode gains, and DMR_OFFSET.
// TODO: the 878's calibration block address and layout are unverified; with none found the defaults are used.
static void cal_values(void)
{
	uint8_t v[sizeof(cal_audio_default)];
	uint32_t base = !d878uvii_nand_ready() ? 0 : cal_current(CAL_A) ? CAL_A : cal_current(CAL_B) ? CAL_B : 0;

	if (base == 0 || !d878uvii_nand_read(base + CAL_AUDIO, v, sizeof(v)))
		memcpy(v, cal_audio_default, sizeof(v));
	for (int i = 0; i < 2; i++)
		codec_writes[i].value = v[i];
	memcpy(spk_gain, &v[CAL_SPK], sizeof(spk_gain));
	memcpy(mic_gain, &v[CAL_MIC], sizeof(mic_gain));
	if (base == 0 || !d878uvii_nand_read(base + CAL_OFFSET, dmr_offset, sizeof(dmr_offset)))
		memcpy(dmr_offset, cal_offset_default, sizeof(dmr_offset));
}

static const sct_host_t host = {
	.write = hpi_write,
	.read = hpi_read,
	.reset = hpi_reset,
	.delay_ms = hal_delay_ms,
	.now_ms = hal_millis,
	.boot = SCT_BOOT_BLOCK,
	.boot_block = __codec_slot,
	.voice = &fm_voice,
};

static bool port_send(const uint8_t *buf, uint16_t len, void *ctx)
{
	(void)ctx;
	return sct_host_send(&host, buf, len);
}

static bool configure_voice(const sct_voice_t *voice)
{
	rx_config_pending = false;
	rx_config_acked = UINT32_MAX;
	active_vocoder = 0;
	if (sct_host_configure_voice(&host, &rx, voice) != SCT_BOOT_OK)
		return false;
	active_vocoder = voice->vocoder;
	return true;
}

static bool port_ready(void *ctx)
{
	(void)ctx;
	// The boot takes seconds and runs in modem_task, so the screen comes up first: the DMR start waits for its result
	while (!boot_done)
		vTaskDelay(pdMS_TO_TICKS(BOOT_POLL_MS));
	return booted && (!digital_wanted || active_vocoder == VOCODER_AMBE || configure_voice(&dmr_voice));
}

static void port_lock(void *ctx)
{
	(void)ctx;
	if (lock != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
		xSemaphoreTakeRecursive(lock, portMAX_DELAY);
}

static void port_unlock(void *ctx)
{
	(void)ctx;
	if (lock != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
		xSemaphoreGiveRecursive(lock);
}

#if CONFIG_AIR
static void air_lock(void) { port_lock(NULL); }
static void air_unlock(void) { port_unlock(NULL); }
#endif

// DMR_CALL_OPTION and REPORT_FIELD. The same wiring as the 578 (the MCU keys the RF chips, the board's carrier starts
// the sync search, no RF control from the chip), but the AT1846S's demodulated phase polarity is unverified, so
// CR_READY (2, phase reversed) is a TODO.
#define CR_READY	2
static const sct_dmr_port_t port = {
	.send = port_send,
	.call_option = { 0x01, 0x40, 0x42, 0x4F, 0x08 },
	.report_field = 0xFF,
	.rx_ready = CR_READY,
	.rx_settle_ms = 14,
	.burst_edges = d878uvii_burst_edges,
	.start_fields = start_fields,
	.start_count = sizeof(start_fields) / sizeof(start_fields[0]),
	.codec_tx = &hpl_mute,
	.codec_rx = &codec_writes[CODEC_HPL],
	.codec_mic_off = &mic_off,
	.codec_mic_on = &mic_on,
	.codec_start = codec_start,
	.codec_start_count = sizeof(codec_start) / sizeof(codec_start[0]),
	.tx_fields = port_tx_fields,
	.ready = port_ready,
	.lock = port_lock,
	.unlock = port_unlock,
};

static void on_packet(const uint8_t *pkt, uint16_t len, void *ctx)
{
	(void)ctx;
	sct_fields_t fields;
	if (rx_config_pending && sct_fields_begin(&fields, pkt, len, false) &&
	    fields.type == SCT_TYPE_CONTROL && fields.left == 2 && fields.p[0] == rx_field_sent &&
	    fields.p[1] == SCT_ACK_OK) {
		rx_config_acked = rx_config_sent;
		rx_config_pending = false;
	}
	sct_dmr_packet(pkt, len, hal_millis());
}

static void update_rx_config(void)
{
	static sct_pkt_t packet;
	uint32_t now = hal_millis();
	if (rx_config_pending && (int32_t)(now - rx_config_deadline) < 0)
		return;
	// A timeout leaves the applied mode and gain unknown.
	if (rx_config_pending)
		rx_config_acked = UINT32_MAX;
	rx_config_pending = false;
	bool digital = active_vocoder == VOCODER_AMBE;
	uint8_t mode = digital ? 0 : rx_mode_wanted;
	uint8_t percent = volume_wanted;
	uint16_t gain = digital ? (uint16_t)(percent * DMR_RX_GAIN_MAX / 100u) : d878_rx_gain(percent);
	uint32_t command = ((uint32_t)mode << 16) | gain;
	if (command == rx_config_acked)
		return;

	uint8_t digits[] = { (uint8_t)(gain >> 8), (uint8_t)gain };
	sct_pkt_begin(&packet, SCT_TYPE_CONTROL);
	rx_field_sent = digital ? SCT_F_DIGI_SPK_GAIN : ANALOG_CONFIG_FIELD;
	if (digital) {
		sct_pkt_add(&packet, rx_field_sent, digits, sizeof(digits));
	} else {
		uint8_t config[sizeof(analog_config)];
		memcpy(config, analog_config, sizeof(config));
		config[0] = mode;
		memcpy(&config[sizeof(config) - sizeof(digits)], digits, sizeof(digits));
		sct_pkt_add(&packet, rx_field_sent, config, sizeof(config));
	}
	uint16_t len = sct_pkt_end(&packet, false);
	rx_config_pending = sct_host_send(&host, packet.buf, len);
	rx_config_sent = command;
	rx_config_deadline = now + RX_GAIN_REPLY_MS;
}


// Without the boot block the task ends: FM only, nothing to poll
static void modem_task(void *arg)
{
	bool block = arg != NULL;

	if (block) {
		boot_result = sct_host_boot(&host, &rx, BOOT_TIMEOUT_MS);
		booted = boot_result == SCT_BOOT_OK;
		if (booted)
			active_vocoder = VOCODER_ANALOG;
		boot_done = true;
	}
	while (!booted)
		vTaskDelay(portMAX_DELAY);
	for (;;) {
		port_lock(NULL);
		sct_host_poll(&host, &rx, on_packet, NULL);
		bool retry = !digital_wanted && active_vocoder != VOCODER_ANALOG && !configure_voice(&fm_voice);
		if (active_vocoder == (digital_wanted ? VOCODER_AMBE : VOCODER_ANALOG))
			update_rx_config();
		port_unlock(NULL);
		sct_dmr_poll(hal_millis());
#if CONFIG_AIR
		air_tap_poll();
#endif
		vTaskDelay(pdMS_TO_TICKS(retry ? 200u : MODEM_POLL_MS));
	}
}

void d878uvii_modem_volume(uint8_t percent)
{
	volume_wanted = percent > 100u ? 100u : percent;
}

void d878uvii_modem_mode(bool digital)
{
	digital_wanted = digital;
}

uint8_t d878uvii_modem_vocoder(void)
{
	return active_vocoder;
}

void d878uvii_modem_fm_bandwidth(bool wide)
{
	rx_mode_wanted = d878_rx_mode(wide);
}

uint32_t d878uvii_modem_rx_config(void)
{
	return rx_config_acked;
}

bool d878uvii_modem_init(void)
{
	bool block = crc32(__codec_slot, SCT_BOOT_BLOCK_BYTES) == BOOT_BLOCK_CRC32;

	sct_dmr_init(&port);
	if (!block) {
		boot_result = SCT_BOOT_NO_BLOCK;
		boot_done = true;
		return false;
	}
	cal_values();
	lock = xSemaphoreCreateRecursiveMutex();
#if CONFIG_AIR
	d878uvii_air_setup(air_lock, air_unlock);
#endif
	xTaskCreate(modem_task, "modem", MODEM_TASK_STACK, block ? (void *)1 : NULL, MODEM_TASK_PRIORITY, NULL);
	return block;
}

// 2, ready with the phase reversed (the 578's value): the AT1846S's DMR AF output polarity into the baseband is not
// verified, so whether 1 or 2 is the right CR_READY here is a TODO. With the wrong one, no call decodes.
void d878uvii_modem_carrier(bool carrier)
{
	if (!booted)
		return;
	sct_dmr_carrier(carrier ? CR_READY : 0);
}

bool d878uvii_modem_synced(void)
{
	return booted && sct_dmr_synced();
}

uint8_t d878uvii_modem_boot_result(void)
{
	return (uint8_t)boot_result;
}

// board_t.modem_codec: the boot block the codec slot holds, the same check as the start's. The 878's block is the
// same one every stock image carries (CRC 0x024F600A), so this matches once the flashing tool has merged it.
const char *d878uvii_modem_codec(void)
{
	return crc32(__codec_slot, SCT_BOOT_BLOCK_BYTES) == BOOT_BLOCK_CRC32 ? "d878uvii-boot" : NULL;
}

bool d878uvii_modem_booting(void)
{
	return !boot_done;
}

#endif
