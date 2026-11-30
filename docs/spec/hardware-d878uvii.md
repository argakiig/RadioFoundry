<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->

# AT-D878UVII Plus and DMR-6X2 PRO hardware

## 1. Parts and address map

The factory updater identified the tested AT-D878UVII Plus as `D878UV2`
and the DMR-6X2 PRO as `D6X2UV2`. Both reported a GD32F303 with 1 MiB
of program flash. The port uses the GD32F30x platform with a 12 MHz
reference and allocates 96 KiB of SRAM in the linker script.

| Component | Board interface |
| --- | --- |
| SCT3258 DMR baseband | Eight-bit parallel host port. The baseband handles DMR voice and drives the audio codec. |
| AT1846S transceiver | Bit-banged three-wire serial bus. |
| 160 × 128 color display | Eight-bit parallel host bus. The keypad shares the data lines. |
| USB serial | Factory programming and RadioFoundry debug link. |
| GPS and BHT daughterboard | Separate UARTs. BHT supplies Bluetooth PTT and decoded APRS frames where fitted. |

## 2. Wiring used by the port

The pin definitions are in [pins.h](../../boards/d878uvii/pins.h).
The full map contains working assumptions. The earlier closed-radio
tests verified LCD output, USB, keypad and encoder operation, receive
audio, and NAND access.

| Function | Pins |
| --- | --- |
| LCD and keypad drive | PE7–PE14. The LCD controls are PB10–PB13 and PE15. |
| Keypad sense | PA10, PA14, PE1, PB1, PB2 and PC5. The measured `0` key is PE13/PC5 and `*` is PE14/PC5 on both tested units. |
| Channel encoder | PC8 and PC9. |
| SCT3258 host port | PD8–PD15 data, PD2–PD4 strobes, PD5 data-ready and PD6 reset. |
| AT1846S bus | PB3 clock, PB4 data and PB5 chip-select. |
| SPI NAND | PB8 chip-select, PB14 clock, PB15 data out and PA15 data in. |
| USB | PA11 and PA12. |
| Candidate receive sample input | PC1. Its signal response and decoded on-air P25 and NXDN calls remain open tests. |

## 3. Data flash and calibration

The bench read NAND ID `98eb` on both units. The [shared NAND allocator](nand-blocks.md) uses a chip with 2,048 blocks
of 64 pages with 2,048 main bytes and 64 spare bytes per page. Bound each
write-enabled firmware to the audited unit's MCU UID and NAND ID.

| Physical blocks | Use |
| --- | --- |
| 379–380 | Factory calibration read locations used by the port. Transmit power calibration is pending. |
| 1791 | Factory-side comparison block for the audit. |
| 1792–2015 | Extended RadioFoundry ID database. |
| 2016–2047 | RadioFoundry sector allocator for settings, codeplug and journal. |

The BTECH had one existing factory bad-block marker in the ID database
range. The AnyTone had a previously written RadioFoundry settings
block. Both were checked before enabling writes. Persistent settings,
cold-boot codeplug readback, and ID database lookups in extended NAND
passed on both units on the earlier bench builds.

## 4. Install and recovery

The factory updater enumerates as `28e9:018a`. Hold PTT and the top side
key during power-on. The red LED blinks and the display stays dark.
The image begins at `0x08004000`. The factory loader uses the first
16 KiB of program flash.

The stock package supplies the SCT3258 boot block for the installed
image. The tested packages were AnyTone V4.00 and BTECH V1.21a. The
factory codeplug reads taken before and after the NAND stages matched
on each radio. The [bring-up guide](../testing/d878uvii-bringup.md)
covers the build options and the recovery command.

Custom transmit is guarded. A conducted FM reference, PA output and
DMR burst gating remain separate bench work.
