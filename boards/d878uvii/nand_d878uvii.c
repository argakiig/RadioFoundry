// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII SPI NAND: a Toshiba TC58CVG1S3HRAIG-class part (2 Gbit = 256 MB, 2048 blocks), on GPIO pins,
// bit-banged. Adapted from boards/d578uv/nand_d578uv.c; the 878's pin order differs (CLK PB14, MOSI PB15 — the 578
// has them the other way round), but this file only uses the pins.h macros, so it follows the board's pin map.
// With CONFIG_NAND_STORAGE the core's storage lives in RadioFoundry's own block range (flash_d878uvii.c, not written
// yet), the only blocks this driver will program or erase.
//
// The block-range constants and the nand_dev_t externs live in d878uvii.h.
#include "d878uvii.h"
#include "config.h"
#include "pins.h"
#include "d878_nand_policy.h"
#if D878_NAND_WRITE_LEVEL
#include "d878_bench_unit.h"
#if !CONFIG_NAND_STORAGE
#error "The NAND write stages require CONFIG_NAND_STORAGE"
#endif
#endif
#include "mcu_io.h"
#include "flash/spi_nand/spi_nand.h"
#include "hal_time.h"
#if D878_NAND_AUDIT
#include "storage/storage.h"
#include <stdio.h>
#endif
#include "app/watchdog.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#if CONFIG_NAND_STORAGE
_Static_assert(D878UVII_NAND_IDDB_FIRST + D878UVII_NAND_IDDB_BLOCKS == D878UVII_NAND_RFOUNDRY_FIRST,
	       "the write window is one run of blocks: the ID database's range right below the sectors'");
#endif

static void chip_select(bool active)
{
	mcu_pin_write(PIN_NAND_CS, !active);
}

// Mode 0, MSB first: data out while the clock is low, sampled on the rising edge. GPIO stores at 120 MHz keep each
// half period well above the chip's minimum
static uint8_t xfer_byte(uint8_t out)
{
	uint8_t in = 0;
	for (uint8_t m = 0x80; m != 0; m >>= 1) {
		mcu_pin_write(PIN_NAND_MOSI, (out & m) != 0);
		mcu_pin_write(PIN_NAND_CLK, true);
		if (mcu_pin_read(PIN_NAND_MISO)) {
			in |= m;
		}
		mcu_pin_write(PIN_NAND_CLK, false);
	}
	return in;
}

static bool xfer(const uint8_t *tx, uint8_t *rx, uint32_t len)
{
	for (uint32_t i = 0; i < len; i++) {
		uint8_t v = xfer_byte(tx != NULL ? tx[i] : 0xFF);
		if (rx != NULL) {
			rx[i] = v;
		}
	}
	return true;
}

static const spi_bus_t bus = { .select = chip_select, .xfer = xfer };
// 2 KB pages with 64 spare bytes (on-die ECC on, its default), 64 pages per block. The 878 carries 2 Gbit = 2048
// blocks, the same count as the 578's 2 Gbit part; confirm the exact density against the part's ID byte on a radio.
static spi_nand_t nand = {
	.bus = &bus,
	.page_size = 2048,
	.spare_size = 64,
	.pages_per_block = 64,
	.blocks = 2048,
#if CONFIG_NAND_STORAGE
	// Feature 0xB0: ECC on, high speed read off. Every block locked (0xA0 = 0x38) except during a program or erase.
	// Writes only in RadioFoundry's ranges.
	.config = 0x10,
	.lock_all = 0x38,
#if D878_NAND_WRITE_LEVEL == 1
	.write_first = D878UVII_NAND_RFOUNDRY_FIRST,
	.write_blocks = D878UVII_NAND_RFOUNDRY_BLOCKS,
#elif D878_NAND_WRITE_LEVEL == 2
	.write_first = D878UVII_NAND_IDDB_FIRST,
	.write_blocks = D878UVII_NAND_IDDB_BLOCKS + D878UVII_NAND_RFOUNDRY_BLOCKS,
#endif
#endif
};

static bool ready;
#if D878_NAND_WRITE_LEVEL
static bool approved_part_and_unit;
#endif
static SemaphoreHandle_t lock;


void d878uvii_nand_lock(void)
{
	if (lock != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
		xSemaphoreTakeRecursive(lock, portMAX_DELAY);
	}
}

void d878uvii_nand_unlock(void)
{
	if (lock != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
		xSemaphoreGiveRecursive(lock);
	}
}

bool d878uvii_nand_init(void)
{
	if (lock == NULL) {
		lock = xSemaphoreCreateRecursiveMutex();
	}
	mcu_pin_out(PIN_NAND_CS, true, false);
	mcu_pin_out(PIN_NAND_CLK, false, false);
	mcu_pin_out(PIN_NAND_MOSI, false, false);
	mcu_pin_in(PIN_NAND_MISO, MCU_PULL_UP);
	d878uvii_nand_lock();
	ready = spi_nand_probe(&nand);
#if D878_NAND_WRITE_LEVEL
	// Read from the probed device. The 98EB geometry is the only one validated for this bench.
	approved_part_and_unit = ready && d878uvii_nand_id() == 0x98ebu && d878_bench_unit_matches();
#endif
	d878uvii_nand_unlock();
	return ready;
}

bool d878uvii_nand_writes_enabled(void)
{
#if D878_NAND_WRITE_LEVEL
	return ready && approved_part_and_unit;
#else
	return false;
#endif
}

bool d878uvii_nand_ready(void)
{
	return ready;
}

uint16_t d878uvii_nand_id(void)
{
	return (uint16_t)(nand.manufacturer << 8 | nand.device);
}

bool d878uvii_nand_read(uint32_t addr, void *buf, uint32_t len)
{
	d878uvii_nand_lock();
	bool ok = ready && spi_nand_read(&nand, addr, buf, len);
	d878uvii_nand_unlock();
	return ok;
}

#if CONFIG_NAND_STORAGE
// RadioFoundry's ranges as the layers see them (nand_dev_t): blocks and pages from the range's first block, the range
// in ctx. The driver's write window refuses anything outside both as well
typedef struct {
	uint16_t first, blocks;
} range_t;

static const range_t sectors_range = { D878UVII_NAND_RFOUNDRY_FIRST, D878UVII_NAND_RFOUNDRY_BLOCKS };
static const range_t iddb_range = { D878UVII_NAND_IDDB_FIRST, D878UVII_NAND_IDDB_BLOCKS };

#define PPB		64u

static uint32_t pages(const range_t *r)
{
	return (uint32_t)r->blocks * PPB;
}

static uint32_t first_page(const range_t *r)
{
	return (uint32_t)r->first * PPB;
}

static bool dev_read(void *ctx, uint32_t page, uint16_t column, void *buf, uint32_t len)
{
	const range_t *r = ctx;
	d878uvii_nand_lock();
	bool ok = ready && page < pages(r) && spi_nand_read_page(&nand, first_page(r) + page, column, buf, len);
	d878uvii_nand_unlock();
	return ok;
}

#if D878_NAND_WRITE_LEVEL
#define MAX_CHUNKS 2u

static bool writable_range(const range_t *range)
{
	return d878uvii_nand_writes_enabled() &&
	       (range == &sectors_range || (D878_NAND_WRITE_LEVEL == 2 && range == &iddb_range));
}

static nand_result_t nand_result(spi_nand_result_t result)
{
	return result == SPI_NAND_DONE ? NAND_OK : result == SPI_NAND_FAILED ? NAND_FAILED : NAND_ERROR;
}

static nand_result_t dev_program(void *ctx, uint32_t page, uint32_t src, const nand_chunk_t *chunks, unsigned n)
{
	const range_t *range = ctx;
	if (!writable_range(range) || page >= pages(range) || n > MAX_CHUNKS ||
	    (src != NAND_SECTORS_NO_PAGE && src >= pages(range)))
		return NAND_ERROR;
	spi_nand_chunk_t data[MAX_CHUNKS];
	for (unsigned i = 0; i < n; i++)
		data[i] = (spi_nand_chunk_t){ chunks[i].column, chunks[i].len, chunks[i].data };
	const uint32_t first = first_page(range);
	d878uvii_nand_lock();
	spi_nand_result_t result = spi_nand_program(&nand, first + page,
		src == NAND_SECTORS_NO_PAGE ? SPI_NAND_NO_PAGE : first + src, data, n);
	d878uvii_nand_unlock();
	return nand_result(result);
}

static nand_result_t dev_erase(void *ctx, uint16_t block)
{
	const range_t *range = ctx;
	if (!writable_range(range) || block >= range->blocks)
		return NAND_ERROR;
	d878uvii_nand_lock();
	spi_nand_result_t result = spi_nand_erase(&nand, range->first + block);
	d878uvii_nand_unlock();
	return nand_result(result);
}

#else
// Return a generic error so an attempted write cannot mark a healthy block bad.
static nand_result_t dev_program(void *ctx, uint32_t page, uint32_t src, const nand_chunk_t *chunks, unsigned n)
{
	(void)ctx;
	(void)page;
	(void)src;
	(void)chunks;
	(void)n;
	return NAND_ERROR;
}

static nand_result_t dev_erase(void *ctx, uint16_t block)
{
	(void)ctx;
	(void)block;
	return NAND_ERROR;
}

#endif

static bool dev_block_bad(void *ctx, uint16_t block, bool *bad)
{
	const range_t *rg = ctx;
	d878uvii_nand_lock();
	bool ok = ready && block < rg->blocks && spi_nand_block_bad(&nand, rg->first + block, bad);
	d878uvii_nand_unlock();
	return ok;
}

static void dev_mark_bad(void *ctx, uint16_t block)
{
#if D878_NAND_WRITE_LEVEL
	const range_t *range = ctx;
	if (writable_range(range) && block < range->blocks) {
		d878uvii_nand_lock();
		spi_nand_mark_bad(&nand, range->first + block);
		d878uvii_nand_unlock();
	}
#else
	(void)ctx;
	(void)block;
#endif
}

// The sector layer's long loops keep the CPU with busy waits: the watchdog is fed per block or sector, and every
// DEV_BUSY_YIELD_MS of such work gives the other tasks one tick
#define DEV_BUSY_YIELD_MS	20u

static void dev_busy(void *ctx)
{
	static uint32_t last_yield;
	(void)ctx;
	uint32_t now = hal_millis();
#if CONFIG_WATCHDOG
	watchdog_kick(now);
#endif
	if (now - last_yield >= DEV_BUSY_YIELD_MS && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
		vTaskDelay(1);
		last_yield = hal_millis();
	}
}

// The factory's block test leaves ten 0x55 bytes at the start of each block, the rest erased (read on a radio): blank
// to the sector layer
static const uint8_t factory_mark[10] = { 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55 };

#if D878_NAND_AUDIT
#ifndef D878_AUDIT_FIRST
#define D878_AUDIT_FIRST 1791u
#endif
#ifndef D878_AUDIT_LAST
#define D878_AUDIT_LAST 2047u
#endif
_Static_assert(D878_AUDIT_FIRST <= D878_AUDIT_LAST && D878_AUDIT_LAST < 2048u, "invalid NAND audit range");

// One block per DebugLink diagnostics call. Audit only: the production read path keeps its ECC policy.
void d878uvii_nand_audit(char *buf, uint8_t len)
{
	static uint16_t next = D878_AUDIT_FIRST;
	static uint8_t data[2048 + 64];
	d878uvii_nand_lock();
	if (next > D878_AUDIT_LAST) {
		d878uvii_nand_unlock();
		snprintf(buf, len, "audit done");
		return;
	}

	const unsigned block = next++;
	unsigned unexpected = 0, unreadable = 0;
	uint32_t crc = 0;
	bool bad = false;
	if (!ready || d878uvii_nand_id() != 0x98ebu || !spi_nand_block_bad(&nand, block, &bad)) {
		unreadable = PPB;
	} else if (!bad) {
		for (unsigned p = 0; p < PPB; p++) {
			if (!spi_nand_read_page(&nand, block * PPB + p, 0, data, sizeof(data))) {
				unreadable++;
			} else {
				bool marker = p == 0;
				for (unsigned i = 0; i < sizeof(factory_mark); i++)
					marker &= data[i] == factory_mark[i];
				bool blank = true;
				for (unsigned i = marker ? sizeof(factory_mark) : 0; i < sizeof(data); i++)
					blank &= data[i] == 0xffu;
				unexpected += !blank;
				crc = storage_crc32(crc, data, sizeof(data));
			}
			dev_busy(NULL);
		}
	}
	d878uvii_nand_unlock();
	snprintf(buf, len, "audit %u %08lx %u %u %u", block, (unsigned long)crc, unexpected, unreadable, (unsigned)bad);
}
#endif

const nand_dev_t d878uvii_nand_dev = {
	.ctx = (void *)&sectors_range,
	.pages_per_block = PPB,
	.blocks = D878UVII_NAND_RFOUNDRY_BLOCKS,
	.spare_size = 64,
	.read = dev_read,
	.program = dev_program,
	.erase = dev_erase,
	.block_bad = dev_block_bad,
	.mark_bad = dev_mark_bad,
	.busy = dev_busy,
	.factory_mark = factory_mark,
	.factory_mark_len = sizeof(factory_mark),
};

const nand_dev_t d878uvii_nand_iddb_dev = {
	.ctx = (void *)&iddb_range,
	.pages_per_block = PPB,
	.blocks = D878UVII_NAND_IDDB_BLOCKS,
	.spare_size = 64,
	.read = dev_read,
	.program = dev_program,
	.erase = dev_erase,
	.block_bad = dev_block_bad,
	.mark_bad = dev_mark_bad,
	.busy = dev_busy,
	.factory_mark = factory_mark,
	.factory_mark_len = sizeof(factory_mark),
};

#endif
