# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
"""Collect sequential physical block reports from the read-only audit image."""

import argparse
import json
from pathlib import Path
import re


BLOCK = re.compile(r"^audit (\d+) ([0-9a-f]{8}) (\d+) (\d+) ([01])$")
ID = re.compile(r"^nand ([0-9a-f]{4})\b")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--first", type=int, default=1791)
    parser.add_argument("--last", type=int, default=2047)
    parser.add_argument("--blank-from", type=int, help="first block that must be blank")
    parser.add_argument("--blank-through", type=int, default=2047)
    parser.add_argument("--compare", type=Path, help="previous audit from this radio")
    parser.add_argument("--preserve-through", type=int, help="compare blocks up through this block")
    args = parser.parse_args()
    if not 0 <= args.first <= args.last <= 2047:
        parser.error("require 0 <= first <= last <= 2047")
    if args.blank_from is not None and not args.first <= args.blank_from <= args.blank_through <= args.last:
        parser.error("the blank check must fall inside the scanned range")
    if bool(args.compare) != (args.preserve_through is not None):
        parser.error("--compare and --preserve-through must be used together")
    if args.preserve_through is not None and not args.first <= args.preserve_through <= args.last:
        parser.error("the comparison must fall inside the scanned range")

    earlier = {}
    if args.compare:
        header, *previous = map(json.loads, args.compare.read_text().splitlines())
        earlier = {row["block"]: row for row in previous}

    from rfoundry_debug import DebugLink, GET_DIAG

    def board_diag(radio):
        # First board NAND line: 2 summary, 4 DMR, 1 board baseband line.
        _, reply = radio.request(GET_DIAG, b"\x07")
        if len(reply) < 5 or reply[4] != 0xff:
            raise SystemExit(f"Incomplete board diagnostic response: {reply!r}")
        return reply[:4], reply[5:].decode("ascii").splitlines()


    failures = []
    with DebugLink(port=args.port, timeout=8) as radio:
        chip = radio.chip()
        if args.compare and list(chip["uid"]) != header["chip"]["uid"]:
            raise SystemExit("The previous audit belongs to another radio.")
        print(json.dumps({"chip": chip, "first": args.first, "last": args.last}), flush=True)
        for block in range(args.first, args.last + 1):
            _, lines = board_diag(radio)
            chip_id = next((m[1] for line in lines if (m := ID.match(line))), None)
            record = next((m for line in lines if (m := BLOCK.fullmatch(line))), None)
            if chip_id != "98eb":
                raise SystemExit(f"Expected NAND ID 98eb, got {chip_id!r}")
            if record is None or int(record[1]) != block:
                raise SystemExit(f"Expected block {block}. Reboot the audit image at the home screen and retry: {lines!r}")
            _, crc, unexpected, unreadable, bad = record.groups()
            report = {
                "block": block, "crc32": crc, "unexpected": int(unexpected),
                "unreadable": int(unreadable), "marked_bad": bad == "1",
            }
            print(json.dumps(report), flush=True)
            if args.blank_from is not None and args.blank_from <= block <= args.blank_through:
                if int(unreadable) or int(unexpected):
                    failures.append(f"block {block} is unreadable or nonblank")
            if args.compare and block <= args.preserve_through and report != earlier.get(block):
                failures.append(f"block {block} changed or was absent from the previous audit")
        _, lines = board_diag(radio)
        if "audit done" not in lines:
            raise SystemExit("The audit image range extends beyond the requested range.")
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main()
