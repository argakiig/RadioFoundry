// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The shared NAND sector allocator backs settings and the codeplug. The
// shared block layer maps the extended ID database into the same flash device.
#include "d878uvii.h"
#include "d878_nand_policy.h"
#include "config.h"
#include "flash/nand_blocks/nand_blocks.h"

#if CONFIG_NAND_STORAGE

#define SECTORS		(0x260000u / NAND_SECTORS_SECTOR)
#define EXT		0x120000u					// where the ID database's range starts
#define EXT_SIZE	((uint32_t)D878UVII_NAND_IDDB_LOGICAL * 64u * NAND_BLOCKS_PAGE)
#define EXT_END		(EXT + EXT_SIZE)

// Not const: without the ID database's range (it didn't mount) the image ends at EXT
static hal_flash_map_t map = {
	.settings_addr = 0x011000u,
	.settings_size = 0x008000u,	// 8 sectors
	.journal_addr = 0x019000u,	// 2 sectors
	.openfw_eeprom = 0x000000u,
	.openfw_flash = 0x020000u,
	.openfw_end = 0x1920000u,	// EXT_END
	.calibration_addr = 0,
	.calibration_size = 0,
	.native_addr = 0x1920000u,
	.native_size = 0x100000u,
	.staging_addr = 0x1A20000u,
	.staging_size = 0x040000u,
};
_Static_assert(EXT_END == 0x1920000u, "the map's literals (tools/boards.py reads them) follow EXT_END");

static uint16_t sector_map[SECTORS];
static uint8_t block_live[D878UVII_NAND_RFOUNDRY_BLOCKS];
static uint8_t block_flags[D878UVII_NAND_RFOUNDRY_BLOCKS];
static uint32_t block_order[D878UVII_NAND_RFOUNDRY_BLOCKS];
static nand_sectors_t layer = {
	.dev = &d878uvii_nand_dev,
	.sectors = SECTORS,
	.map = sector_map,
	.live = block_live,
	.flags = block_flags,
	.order = block_order,
};

static uint16_t ext_map[D878UVII_NAND_IDDB_LOGICAL];
static uint8_t ext_flags[D878UVII_NAND_IDDB_BLOCKS];
static nand_blocks_t ext = {
	.dev = &d878uvii_nand_iddb_dev,
	.blocks = D878UVII_NAND_IDDB_LOGICAL,
	.map = ext_map,
	.flags = ext_flags,
};
static bool ext_up;

static bool in_ext(uint32_t *a)
{
	if (*a >= EXT && *a < EXT_END) {
		*a -= EXT;
		return true;
	}
	if (*a >= EXT_END) {
		*a -= EXT_SIZE;
	}
	return false;
}

static uint32_t span(uint32_t addr, uint32_t len)
{
	uint32_t edge = addr < EXT ? EXT : addr < EXT_END ? EXT_END : 0xFFFFFFFFu;
	return edge - addr < len ? edge - addr : len;
}

static bool init(void)
{
	return d878uvii_flash_init();
}

static bool rd(uint32_t addr, void *buf, uint32_t len)
{
	uint8_t *p = buf;
	bool ok = true;
	d878uvii_nand_lock();
	while (ok && len > 0) {
		uint32_t n = span(addr, len), a = addr;
		ok = in_ext(&a) ? ext_up && nand_blocks_read(&ext, a, p, n) : nand_sectors_read(&layer, a, p, n);
		addr += n;
		p += n;
		len -= n;
	}
	d878uvii_nand_unlock();
	return ok;
}

static bool sync_ext(void)
{
	return !ext_up || nand_blocks_sync(&ext);
}

#if D878_NAND_WRITE_LEVEL
static bool write_allowed(uint32_t addr, uint32_t len)
{
	return d878uvii_nand_writes_enabled() &&
	       d878_nand_span_allowed(D878_NAND_WRITE_LEVEL, addr, len, map.settings_addr, map.settings_size,
	                              d878uvii_flash.size);
}
#endif

static bool wr(uint32_t addr, const void *buf, uint32_t len)
{
#if D878_NAND_WRITE_LEVEL
	if (!write_allowed(addr, len))
		return false;
#endif
	const uint8_t *p = buf;
	bool ok = true;
	d878uvii_nand_lock();
	while (ok && len > 0) {
		uint32_t n = span(addr, len), a = addr;
		ok = in_ext(&a) ? ext_up && nand_blocks_write(&ext, a, p, n) : sync_ext() && nand_sectors_write(&layer, a, p, n);
		addr += n;
		p += n;
		len -= n;
	}
	d878uvii_nand_unlock();
	return ok;
}

static bool er(uint32_t addr)
{
#if D878_NAND_WRITE_LEVEL
	if (addr % NAND_SECTORS_SECTOR || !write_allowed(addr, NAND_SECTORS_SECTOR))
		return false;
#endif
	d878uvii_nand_lock();
	bool ok = in_ext(&addr) ? ext_up && nand_blocks_erase(&ext, addr) : sync_ext() && nand_sectors_erase(&layer, addr);
	d878uvii_nand_unlock();
	return ok;
}

static bool rep(uint32_t addr, const void *data)
{
#if D878_NAND_WRITE_LEVEL
	if (addr % NAND_SECTORS_SECTOR || !write_allowed(addr, NAND_SECTORS_SECTOR))
		return false;
#endif
	d878uvii_nand_lock();
	bool ok = in_ext(&addr) ? ext_up && nand_blocks_replace(&ext, addr, data) :
				  sync_ext() && nand_sectors_replace(&layer, addr, data);
	d878uvii_nand_unlock();
	return ok;
}

static bool syn(void)
{
	d878uvii_nand_lock();
	bool ok = sync_ext();
	d878uvii_nand_unlock();
	return ok;
}

hal_flash_t d878uvii_flash = {
	.init = init,
	.size = 0,
	.erase_size = NAND_SECTORS_SECTOR,
	.read = rd,
	.write = wr,
	.erase = er,
	.replace = rep,
	.sync = syn,
	.map = &map,
};

bool d878uvii_flash_init(void)
{
	d878uvii_nand_lock();
	bool ok = d878uvii_nand_ready() && nand_sectors_mount(&layer);
	ext_up = ok && nand_blocks_mount(&ext);
	if (!ext_up) {
		map.openfw_end = EXT;
	}
	d878uvii_nand_unlock();
	d878uvii_flash.size = ok ? nand_sectors_size(&layer) + EXT_SIZE : EXT; // Embedded codeplug is readable without NAND.
	return ok;
}

#endif
