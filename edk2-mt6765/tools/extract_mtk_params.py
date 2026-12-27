#!/usr/bin/env python3
"""Inspect an Oppo A31 (MT6765) boot.img and/or /proc/iomem dump to extract real offsets."""

from __future__ import annotations

import argparse
import pathlib
import re
import struct
import sys


def inspect_bootimg(path: pathlib.Path) -> None:
    data = path.read_bytes()
    if data[:8] != b"ANDROID!":
        print(f"[!] {path} is not a standard Android boot image (bad magic).")
        return
    (
        kernel_size,
        kernel_addr,
        ramdisk_size,
        ramdisk_addr,
        second_size,
        second_addr,
        tags_addr,
        page_size,
        header_version,
        os_version,
    ) = struct.unpack_from("<10I", data, 8)
    print(f"=== Android Boot Image: {path} ===")
    print(f"  header_version : {header_version}")
    print(f"  page_size      : {page_size}")
    print(f"  kernel_size    : 0x{kernel_size:X} ({kernel_size} bytes)")
    print(f"  kernel_addr    : 0x{kernel_addr:08X}")
    print(f"  ramdisk_size   : 0x{ramdisk_size:X} ({ramdisk_size} bytes)")
    print(f"  ramdisk_addr   : 0x{ramdisk_addr:08X}")
    print(f"  second_addr    : 0x{second_addr:08X}")
    print(f"  tags_addr      : 0x{tags_addr:08X}")
    if header_version >= 2 and len(data) >= 1660:
        dtb_size, dtb_addr = struct.unpack_from("<IQ", data, 1648)
        print(f"  dtb_size       : 0x{dtb_size:X} ({dtb_size} bytes)")
        print(f"  dtb_addr       : 0x{dtb_addr:016X}")
    base = kernel_addr - 0x8000
    print("\nSuggested mkbootimg args (verify against unpacked bootimg info):")
    print(f"  --base 0x{base:08X} \\")
    print(f"  --kernel_offset 0x{kernel_addr - base:08X} \\")
    print(f"  --ramdisk_offset 0x{ramdisk_addr - base:08X} \\")
    print(f"  --second_offset 0x{second_addr - base:08X} \\")
    print(f"  --tags_offset 0x{tags_addr - base:08X} \\")
    print(f"  --header_version {header_version}")


def inspect_iomem(path: pathlib.Path) -> None:
    print(f"\n=== /proc/iomem: {path} ===")
    pattern = re.compile(r"^\s*([0-9a-fA-F]+)-([0-9a-fA-F]+)\s*:\s*(.+)$")
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = pattern.match(line)
        if not m:
            continue
        start = int(m.group(1), 16)
        end = int(m.group(2), 16) + 1
        label = m.group(3).strip()
        if start >= 0x40000000 or any(k in label.lower() for k in ("gic", "uart", "msdc", "wdt")):
            print(f"  0x{start:09X} .. 0x{end:09X}  (size 0x{end - start:08X})  {label}")


def inspect_fb(path: pathlib.Path) -> None:
    text = path.read_text(encoding="utf-8", errors="replace")
    print(f"\n=== Framebuffer / LK log search: {path} ===")
    hits = 0
    for line in text.splitlines():
        if any(k in line.lower() for k in ("fb_base", "fb base", "vram", "framebuffer", "stride", "line_length", "mtkfb")):
            print(f"  {line.strip()}")
            hits += 1
    if hits == 0:
        print("  (no framebuffer hints found)")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bootimg", type=pathlib.Path, help="Dumped stock Oppo A31 boot.img")
    parser.add_argument("--iomem", type=pathlib.Path, help="Saved /proc/iomem from Android shell")
    parser.add_argument("--log", type=pathlib.Path, help="dmesg or LK log for framebuffer address/stride")
    args = parser.parse_args()

    if not any((args.bootimg, args.iomem, args.log)):
        parser.print_help()
        return 1

    if args.bootimg:
        inspect_bootimg(args.bootimg)
    if args.iomem:
        inspect_iomem(args.iomem)
    if args.log:
        inspect_fb(args.log)
    return 0


if __name__ == "__main__":
    sys.exit(main())
