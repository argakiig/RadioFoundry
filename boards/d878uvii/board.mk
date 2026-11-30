# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# AnyTone AT-D878UVII Plus (handheld), GD32F303VGT6 + SCT3258 DMR baseband + AT1846S RF chip + ST7735S
# 160x128 on an 8-bit 8080 parallel bus. The BTECH DMR-6X2 PRO uses this port too.
PLATFORM   := gd32f30x
MCU        := gd32f303
# The image starts where the vendor bootloader starts the application (16 KB bootloader)
APP_BASE   := 0x08004000
# NAND program and erase are disabled by default. A write build must be bound to an audited MCU UID.
D878_NAND_WRITE_LEVEL ?= 0
D878_NAND_AUDIT ?= 0
ifneq ($(filter $(D878_NAND_WRITE_LEVEL),0 1 2),$(D878_NAND_WRITE_LEVEL))
$(error D878_NAND_WRITE_LEVEL must be 0, 1 or 2)
endif
MCU_DEFS += -DD878_NAND_WRITE_LEVEL=$(D878_NAND_WRITE_LEVEL) -DD878_NAND_AUDIT=$(D878_NAND_AUDIT)
MCU_DEFS += -DSETTINGS_RAM_ONLY=$(if $(filter 0,$(D878_NAND_WRITE_LEVEL)),1,0)
ifneq ($(D878_NAND_WRITE_LEVEL),0)
$(foreach n,0 1 2,$(if $(D878_UID$(n)),,$(error set D878_UID$(n) for this NAND write build)))
MCU_DEFS += $(foreach n,0 1 2,-DD878_UID$(n)=$(D878_UID$(n)))
endif
# Task stack sizes for the handheld's profiles (make stack-check).
MCU_DEFS   += -DUI_TASK_STACK_WORDS=608
MCU_DEFS   += -DSTART_TASK_STACK=720
# The handheld bit-bangs every bus (no SPI/I2C/EXMC peripheral): the SCT3258 HPI, the LCD 8080 bus, the
# AT1846S 3-wire and the SPI NAND. The LCD data bus doubles as the keypad matrix drive.
BOARD_DIRS := boards/d878uvii drivers/display/st7735 drivers/flash/spi_nand drivers/input/keymatrix \
              drivers/input/quadrature drivers/modem/sct drivers/rf/rfbus drivers/rf/subaudio drivers/rf/at1846s \
              drivers/gps/nmea_line drivers/gps/gps_rx platform/gd32f30x/gps_uart \
              drivers/bcast/rda5807m drivers/bus/i2c_gpio
# The core's storage on the NAND, with CONFIG_NAND_STORAGE
BOARD_NAND_DIRS := drivers/flash/nand_sectors drivers/flash/nand_blocks
# The 160x128 panel uses a 4 bpp frame buffer to fit with the receive engines.
MCU_DEFS   += -DGFX_INDEXED=1 -DGFX_FB_BYTES=10240u -DGFX_MAX_ROWS=128u

BOARD_PACKET_MODEM := y
BOARD_SLOPE_TAP := y
