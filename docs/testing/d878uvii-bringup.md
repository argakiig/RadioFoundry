<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->

# AT-D878UVII Plus and DMR-6X2 PRO bring-up

Both handhelds use the `d878uvii` board target. See the
[hardware notes](../spec/hardware-d878uvii.md) for the memory map and wiring. The GD32F30x platform,
SCT3258 packet modem, air sample path and NAND drivers are shared code.
The port uses the shared implementation from RadioFoundry
`d578uv-bringup` at `07e479cc`. It builds directly on upstream
`main` at `108d464b`.

An earlier bench build was tested on an AT-D878UVII Plus and a DMR-6X2
PRO. On each radio, persistent settings and the demo codeplug survived a
power cycle. An ID database fixture reached extended NAND and was
restored. The factory codeplug read matched before and after. These
results describe that bench build. The current branch was verified with
host tests and firmware builds.

## Build and inspect

Initialize the submodules and use GNU Arm Embedded GCC. English is the
default for both profiles. The `digital` profile builds FM, conventional
DMR, conventional P25 and NXDN, GPS, and Bluetooth PTT. The `aprs`
profile replaces the P25 and NXDN engines with APRS, including reception
from the BHT daughterboard when present.

```sh
git submodule update --init --recursive
make -j8 BOARD=d878uvii BUILD=build/handheld-digital all stack-check
make -j8 BOARD=d878uvii D878_PROFILE=aprs BUILD=build/handheld-aprs all stack-check
python3 boards/d878uvii/tools/verify_image.py build/handheld-digital/rfoundry_d878uvii.elf guarded
```

The P25 and NXDN engines can be selected on the radio. On-air reception
and speaker audio for those modes still need verification on this
hardware. The transmit callback refuses RF transmit in both profiles. APRS daughterboard
framing has host coverage. An on-air packet capture and Bluetooth accessory
checks remain hardware tests.

## Factory update mode and recovery

Use the command-line updater with each radio's own CDD, CDI and SPI files. The factory updater reports
`D878UV2` for the AnyTone and `D6X2UV2` for the BTECH. The paired
packages verified on the bench are AnyTone V4.00 and BTECH V1.21a.
Hold PTT and the top side key while powering on. Release the keys when
the red LED blinks. The display stays dark.

```sh
python3 tools/anytone_update.py --board d878uvii --port /dev/ttyACM0 --probe
python3 tools/anytone_update.py --board d878uvii --variant GD --stock "$stock" \
  build/handheld-digital/rfoundry_d878uvii.bin --dry-run
python3 tools/anytone_update.py --board d878uvii --variant GD --port /dev/ttyACM0 --stock "$stock" \
  build/handheld-digital/rfoundry_d878uvii.bin
python3 tools/anytone_update.py --board d878uvii --variant GD --port /dev/ttyACM0 --restore "$stock"
```

The restore command is the recovery step. Confirm the updater's exact
model before installing or restoring either package. The stock CDD
supplies the baseband boot block locally. The programming account needs
serial port access and the Python interpreter needs `pyserial`.

## NAND stages

Save and repeat a stock CPS read for each unit. Test that unit's NAND with
an audit-only build before enabling writes.

```sh
make -j8 BOARD=d878uvii D878_NAND_AUDIT=1 BUILD=build/handheld-audit all stack-check
PYTHONPATH=tools python3 boards/d878uvii/tools/audit_nand.py \
  --port /dev/ttyACM0 --blank-from 1792 > nand-before.jsonl
python3 tools/rfoundry_debug.py --port /dev/ttyACM0 storage info
```

Install the audit image and boot to its home screen before running the
reader. It checks NAND ID `98eb` and captures blocks 1791–2047. Block
1791 is the factory-side comparison point. Verify any unexpected content
with a read-only capture. Existing factory bad blocks are excluded from
allocation. Compare the MCU UID with its audit header before any write
build. The UID words below are the three values reported by that header
in order, expressed as hexadecimal literals with a `0x` prefix.

```sh
make -j8 BOARD=d878uvii BUILD=build/handheld-settings D878_NAND_AUDIT=1 \
  D878_NAND_WRITE_LEVEL=1 D878_UID0="$uid0" D878_UID1="$uid1" D878_UID2="$uid2" all stack-check
make -j8 BOARD=d878uvii BUILD=build/handheld-storage D878_NAND_AUDIT=1 \
  D878_NAND_WRITE_LEVEL=2 D878_UID0="$uid0" D878_UID1="$uid1" D878_UID2="$uid2" all stack-check
```

Level 1 allows settings writes in physical blocks 2016–2047. Confirm
the setting persists after restarting and verify blocks 1791–2015
against the first audit. Level 2 also enables codeplug and ID database
writes in physical blocks 1792–2047 and opens the Fast CPS interface.
Verify codeplug readback after a cold restart and repeat the stock CPS
read after restoring stock. For an on-radio ID database test, start
with an empty database and preserve every affected logical block.
