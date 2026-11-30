// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// GD32F30x system services (hal_system.h): chip identity, memory reads, reboot. No ROM bootloader entry from software
// yet: the vendor bootloader's own update mode is the way back (the board's hardware page)
#include <string.h>
#include "config.h"
#include "platform.h"
#include "board.h"
#include "hal_system.h"
#include "../cortexm/msp_stack.h"
#include "../cortexm/sys_windows.h"
#if CONFIG_SUPPORT_INFO
#include "../cortexm/app_image.h"
#endif
#if CONFIG_CRASH_LOG
#include "hal_crash.h"
#endif

static bool chip(hal_chip_t *c)
{
	memset(c, 0, sizeof(*c));
	c->flash_kb = GD32_FLASH_SIZE_KB;
	c->uid[0] = *(volatile const uint32_t *)(GD32_UID_BASE + 0u);
	c->uid[1] = *(volatile const uint32_t *)(GD32_UID_BASE + 4u);
	c->uid[2] = *(volatile const uint32_t *)(GD32_UID_BASE + 8u);
	c->family = HAL_CHIP_GD32F30X;
	return true;
}

static void read(uint32_t addr, void *dst, size_t n)
{
	memcpy(dst, (const void *)(uintptr_t)addr, n);
}

static bool mem_window(unsigned i, hal_mem_window_t *w)
{
	return cortexm_mem_window(i, w, GD32_FLASH_SIZE_KB);
}

static uint32_t irq_stack_free(void)
{
	return msp_stack_free();
}

static bool reboot(uint8_t mode)
{
	if (mode != HAL_REBOOT_NORMAL) {
		return false;
	}
#if CONFIG_CRASH_LOG
	hal_crash_soft_mark();
#endif
	__disable_irq();
	board_rf_safe();
	NVIC_SystemReset();
	return false;
}

const hal_system_t gd32_system = {
	.chip = chip,
	.read = read,
	.reboot = reboot,
	.mem_window = mem_window,
	.irq_stack_free = irq_stack_free,
	.reg = cortexm_reg,
#if CONFIG_SUPPORT_INFO
	.image = cortexm_image,
#endif
};
