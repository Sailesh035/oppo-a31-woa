#!/usr/bin/env python3
"""Validate MT6765 DeviceMemoryMap.h for overlaps, alignment, and RAM totals."""

from __future__ import annotations

import pathlib
import re
import sys

ENTRY_RE = re.compile(
    r'\{\s*"(?P<name>[^"]+)"\s*,\s*'
    r'(?P<base>0x[0-9a-fA-F]+)\s*,\s*'
    r'(?P<size>0x[0-9a-fA-F]+)\s*,\s*'
    r'(?P<hob>\w+)\s*,\s*'
    r'(?P<rtype>\w+)\s*,\s*'
    r'(?P<rattr>\w+)\s*,\s*'
    r'(?P<mtype>\w+)\s*,\s*'
    r'(?P<cattr>\w+)\s*\}(?P<tail>[^\n]*)'
)


def parse_entries(text: str, extended_ram: bool) -> list[dict]:
    entries = []
    active_stack = [True]
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("#ifdef OPPO_A31_EXTENDED_RAM"):
            active_stack.append(active_stack[-1] and extended_ram)
            continue
        if stripped.startswith("#endif"):
            if len(active_stack) > 1:
                active_stack.pop()
            continue
        if not active_stack[-1]:
            continue
        m = ENTRY_RE.search(line)
        if not m:
            continue
        name = m.group("name")
        if name == "Terminator":
            continue
        base = int(m.group("base"), 16)
        size = int(m.group("size"), 16)
        entries.append(
            {
                "name": name,
                "base": base,
                "size": size,
                "end": base + size,
                "rtype": m.group("rtype"),
                "mtype": m.group("mtype"),
                "verify": "TODO_VERIFY_FROM_DUMP" in m.group("tail"),
            }
        )
    return entries


def validate(label: str, entries: list[dict]) -> int:
    errors = 0
    print(f"\n=== {label} ===")
    ordered = sorted(entries, key=lambda e: (e["base"], e["end"]))
    conv_bytes = 0
    res_bytes = 0
    prev = None
    for e in ordered:
        align_note = ""
        if e["base"] % 0x1000 != 0 or e["size"] % 0x1000 != 0:
            align_note = " [ERROR: NOT 4KB ALIGNED]"
            errors += 1
        verify_note = " [VERIFY_FROM_DUMP]" if e["verify"] else ""
        size_mb = e["size"] / (1024 * 1024)
        print(
            f"  {e['name']:<18} 0x{e['base']:09X} .. 0x{e['end']:09X} "
            f"({size_mb:7.2f} MiB)  {e['rtype']:<7} {e['mtype']:<7}{align_note}{verify_note}"
        )
        if prev is not None and e["base"] < prev["end"]:
            print(
                f"  [ERROR] OVERLAP: '{prev['name']}' (ends 0x{prev['end']:X}) "
                f"overlaps '{e['name']}' (starts 0x{e['base']:X})!"
            )
            errors += 1
        if e["rtype"] == "SYS_MEM" and e["mtype"] == "Conv":
            conv_bytes += e["size"]
        elif e["rtype"] == "MEM_RES" and e["base"] >= 0x40000000:
            res_bytes += e["size"]
        prev = e

    print(
        f"  Totals (DRAM): Conventional={conv_bytes / (1024**2):.2f} MiB, "
        f"Reserved={res_bytes / (1024**2):.2f} MiB, Errors={errors}"
    )
    return errors


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent.parent
    header = root / "MT6765Pkg" / "Include" / "Configuration" / "DeviceMemoryMap.h"
    text = header.read_text(encoding="utf-8")

    err = 0
    err += validate("Default (safe bring-up, EXTENDED_RAM=FALSE)", parse_entries(text, False))
    err += validate("Extended RAM (EXTENDED_RAM=TRUE, 4 GB target)", parse_entries(text, True))
    if err:
        print(f"\nFAILED with {err} error(s).")
        return 1
    print("\nOK: Zero overlaps, all regions 4 KiB aligned.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
