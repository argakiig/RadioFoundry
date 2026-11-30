# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
"""Check the linked callbacks and write a manifest for optional USB readback."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


APP_BASE = 0x08004000
GUARDS = {
    "dev_program": bytes.fromhex("02207047"),
    "dev_erase": bytes.fromhex("02207047"),
    "dev_mark_bad": bytes.fromhex("7047"),
    "tx": bytes.fromhex("00207047"),
}


def linked_symbols(elf):
    lines = subprocess.check_output(
        ["arm-none-eabi-nm", "-S", "--defined-only", str(elf)], text=True
    )
    symbols = {}
    for line in lines.splitlines():
        fields = line.split()
        if len(fields) != 4:
            continue
        address, size, kind, name = fields
        address = int(address, 16)
        if kind in "Tt" and address >= APP_BASE:
            name = re.split(r"\.(?:lto_priv|constprop|isra)\.", name, maxsplit=1)[0]
            symbols.setdefault(name, []).append((address, int(size, 16)))
    return symbols


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("profile", choices=("guarded", "settings", "storage", "fm", "dmr-trace"))
    parser.add_argument("--port", help="also compare callback bytes on the running radio")
    args = parser.parse_args()
    binary = args.elf.with_suffix(".bin").read_bytes()
    symbols = linked_symbols(args.elf)

    checks = {}
    for name, guard in GUARDS.items():
        expected_guard = (
            args.profile not in ("fm", "dmr-trace") if name == "tx"
            else args.profile not in ("settings", "storage")
        )
        candidates = symbols.get(name, [])
        if len(candidates) != 1:
            raise SystemExit(f"{name}: expected one text symbol, found {candidates}")
        address, size = candidates[0]
        offset = address - APP_BASE
        code = binary[offset:offset + size]
        if len(code) != size or (code == guard) != expected_guard:
            raise SystemExit(f"{name}: linked code differs from {args.profile} guard expectation")
        checks[name] = {"address": hex(address), "guarded": expected_guard, "head": code[:16].hex()}

    result = {
        "profile": args.profile,
        "sha256": hashlib.sha256(binary).hexdigest(),
        "bytes": len(binary),
        "callbacks": checks,
    }
    if args.port:
        from rfoundry_debug import DebugLink

        with DebugLink(port=args.port, timeout=4) as radio:
            for name, row in checks.items():
                head = bytes.fromhex(row["head"])
                if radio.read_mem(int(row["address"], 16), len(head)) != head:
                    raise SystemExit(f"{name}: live flash mismatch")
            result["live"] = radio.version()
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
