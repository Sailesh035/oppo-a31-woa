#!/usr/bin/env python3
"""Unpack Android boot.img (v0-v2) and parse embedded FDT/DTB nodes in pure Python."""

from __future__ import annotations

import pathlib
import struct
import sys

FDT_MAGIC = 0xD00DFEED
FDT_BEGIN_NODE = 1
FDT_END_NODE = 2
FDT_PROP = 3
FDT_NOP = 4
FDT_END = 9


def align_up(value: int, align: int) -> int:
    return (value + align - 1) & ~(align - 1)


def read_cstr(buf: bytes, offset: int) -> str:
    end = buf.index(b"\x00", offset)
    return buf[offset:end].decode("ascii", errors="replace")


def parse_fdt(blob: bytes) -> dict:
    magic = struct.unpack_from(">I", blob, 0)[0]
    if magic != FDT_MAGIC:
        raise ValueError(f"Bad FDT magic: 0x{magic:08X}")
    (
        _magic,
        totalsize,
        off_dt_struct,
        off_dt_strings,
        _off_mem_rsvmap,
        version,
        _last_comp_version,
        _boot_cpuid_phys,
        size_dt_strings,
        size_dt_struct,
    ) = struct.unpack_from(">10I", blob, 0)

    strings = blob[off_dt_strings : off_dt_strings + size_dt_strings]
    dt = blob[off_dt_struct : off_dt_struct + size_dt_struct]
    pos = 0
    stack: list[dict] = []
    root = None

    while pos < len(dt):
        token = struct.unpack_from(">I", dt, pos)[0]
        pos += 4
        if token == FDT_BEGIN_NODE:
            end = dt.index(b"\x00", pos)
            name = dt[pos:end].decode("ascii", errors="replace") or "/"
            pos = align_up(end + 1, 4)
            node = {"name": name, "props": {}, "children": []}
            if stack:
                stack[-1]["children"].append(node)
            else:
                root = node
            stack.append(node)
        elif token == FDT_END_NODE:
            stack.pop()
        elif token == FDT_PROP:
            plen, nameoff = struct.unpack_from(">II", dt, pos)
            pos += 8
            val = dt[pos : pos + plen]
            pos = align_up(pos + plen, 4)
            pname = read_cstr(strings, nameoff)
            stack[-1]["props"][pname] = val
        elif token == FDT_NOP:
            continue
        elif token == FDT_END:
            break
        else:
            raise ValueError(f"Unknown FDT token {token} at {pos - 4}")

    return {"version": version, "totalsize": totalsize, "root": root}


def decode_cells(raw: bytes, addr_cells: int, size_cells: int) -> list[tuple[int, int]]:
    unit = (addr_cells + size_cells) * 4
    out = []
    for off in range(0, len(raw) - (len(raw) % unit), unit):
        vals = struct.unpack_from(f">{addr_cells + size_cells}I", raw, off)
        addr = 0
        for v in vals[:addr_cells]:
            addr = (addr << 32) | v
        size = 0
        for v in vals[addr_cells:]:
            size = (size << 32) | v
        out.append((addr, size))
    return out


def decode_u32(raw: bytes) -> int:
    return struct.unpack_from(">I", raw, 0)[0]


def decode_strs(raw: bytes) -> list[str]:
    return [p.decode("utf-8", errors="replace") for p in raw.rstrip(b"\x00").split(b"\x00") if p]


def find_child(node: dict, name: str) -> dict | None:
    for c in node["children"]:
        if c["name"] == name or c["name"].startswith(name + "@"):
            return c
    return None


def unpack_bootimg(path: pathlib.Path, out_dir: pathlib.Path) -> dict:
    data = path.read_bytes()
    out_dir.mkdir(parents=True, exist_ok=True)
    if data[:8] != b"ANDROID!":
        raise ValueError("Not an ANDROID! boot image")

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
    name = data[48:64].rstrip(b"\x00").decode("ascii", errors="replace")
    cmdline = data[64:576].rstrip(b"\x00").decode("ascii", errors="replace")
    extra_cmdline = data[608:1632].rstrip(b"\x00").decode("ascii", errors="replace")
    recovery_dtbo_size = 0
    dtb_size = 0
    dtb_addr = 0
    if header_version >= 1:
        recovery_dtbo_size = struct.unpack_from("<I", data, 1632)[0]
    if header_version >= 2:
        dtb_size, dtb_addr = struct.unpack_from("<IQ", data, 1648)

    offset = page_size
    kernel = data[offset : offset + kernel_size]
    offset += align_up(kernel_size, page_size)
    ramdisk = data[offset : offset + ramdisk_size]
    offset += align_up(ramdisk_size, page_size)
    second = data[offset : offset + second_size]
    offset += align_up(second_size, page_size)
    recovery_dtbo = data[offset : offset + recovery_dtbo_size]
    offset += align_up(recovery_dtbo_size, page_size)
    dtb = data[offset : offset + dtb_size]

    (out_dir / "kernel").write_bytes(kernel)
    if ramdisk:
        (out_dir / "ramdisk").write_bytes(ramdisk)
    if dtb:
        (out_dir / "dtb").write_bytes(dtb)

    os_ver_raw = os_version >> 11
    a, b, c = (os_ver_raw >> 14) & 0x7F, (os_ver_raw >> 7) & 0x7F, os_ver_raw & 0x7F
    patch_raw = os_version & 0x7FF
    pyear = 2000 + ((patch_raw >> 4) & 0x7F)
    pmonth = patch_raw & 0xF

    print(f"Boot image size  : {len(data)} bytes ({len(data)/1048576:.2f} MiB)")
    print(f"Header version   : {header_version}")
    print(f"OS version       : Android {a}.{b}.{c} (patch {pyear}-{pmonth:02d})")
    print(f"Board name       : {name!r}")
    print(f"Page size        : {page_size}")
    print(f"Kernel size/addr : 0x{kernel_size:X} @ 0x{kernel_addr:08X}")
    print(f"Ramdisk size/addr: 0x{ramdisk_size:X} @ 0x{ramdisk_addr:08X}")
    print(f"Second size/addr : 0x{second_size:X} @ 0x{second_addr:08X}")
    print(f"Tags addr        : 0x{tags_addr:08X}")
    print(f"DTB size/addr    : 0x{dtb_size:X} @ 0x{dtb_addr:016X}")
    print(f"Cmdline          : {cmdline + extra_cmdline}")
    print(f"Kernel magic     : {kernel[:16].hex()} ({kernel[56:60]!r} if arm64 Image)")

    # Scan for appended DTBs inside header OR gzipped/raw kernel tail
    dtbs = []
    if dtb:
        idx = 0
        while idx < len(dtb):
            pos = dtb.find(struct.pack(">I", FDT_MAGIC), idx)
            if pos < 0:
                break
            if pos + 8 <= len(dtb):
                tsize = struct.unpack_from(">I", dtb, pos + 4)[0]
                if 64 <= tsize <= len(dtb) - pos:
                    dtbs.append((f"dtb_section+0x{pos:X}", dtb[pos : pos + tsize]))
                    idx = pos + tsize
                    continue
            idx = pos + 4
    if not dtbs:
        idx = 0
        while idx < len(kernel):
            pos = kernel.find(struct.pack(">I", FDT_MAGIC), idx)
            if pos < 0:
                break
            if pos + 8 <= len(kernel):
                tsize = struct.unpack_from(">I", kernel, pos + 4)[0]
                if 4096 <= tsize <= len(kernel) - pos:
                    dtbs.append((f"kernel+0x{pos:X}", kernel[pos : pos + tsize]))
                    idx = pos + tsize
                    continue
            idx = pos + 4

    print(f"\nFound {len(dtbs)} DTB blob(s)")
    for i, (src, blob) in enumerate(dtbs):
        p = out_dir / f"extracted_{i}.dtb"
        p.write_bytes(blob)
        print(f"  [{i}] {src}: {len(blob)} bytes -> {p}")
    return {"dtbs": dtbs, "kernel_addr": kernel_addr, "ramdisk_addr": ramdisk_addr,
            "second_addr": second_addr, "tags_addr": tags_addr, "dtb_addr": dtb_addr,
            "header_version": header_version, "page_size": page_size,
            "cmdline": cmdline + extra_cmdline}


def summarize_fdt(root: dict) -> None:
    print("\n--- Root ---")
    for k in ("model", "compatible"):
        if k in root["props"]:
            print(f"  {k}: {decode_strs(root['props'][k])}")
    ac = decode_u32(root["props"]["#address-cells"]) if "#address-cells" in root["props"] else 2
    sc = decode_u32(root["props"]["#size-cells"]) if "#size-cells" in root["props"] else 2
    print(f"  #address-cells={ac}, #size-cells={sc}")

    chosen = find_child(root, "chosen")
    if chosen:
        print("\n--- /chosen ---")
        for k, v in chosen["props"].items():
            if k in ("bootargs", "stdout-path", "linux,stdout-path"):
                print(f"  {k}: {decode_strs(v)}")
            elif len(v) <= 32:
                print(f"  {k}: 0x{v.hex()}")

    mem = find_child(root, "memory")
    if mem and "reg" in mem["props"]:
        print("\n--- /memory ---")
        for addr, size in decode_cells(mem["props"]["reg"], ac, sc):
            print(f"  0x{addr:09X} .. 0x{addr + size:09X} (size 0x{size:09X} = {size/1048576:.2f} MiB)")

    rsv = find_child(root, "reserved-memory")
    if rsv:
        rac = decode_u32(rsv["props"]["#address-cells"]) if "#address-cells" in rsv["props"] else ac
        rsc = decode_u32(rsv["props"]["#size-cells"]) if "#size-cells" in rsv["props"] else sc
        print(f"\n--- /reserved-memory (#ac={rac}, #sc={rsc}) ---")
        for c in rsv["children"]:
            compat = decode_strs(c["props"]["compatible"]) if "compatible" in c["props"] else []
            if "reg" in c["props"]:
                ranges = decode_cells(c["props"]["reg"], rac, rsc)
                rstr = ", ".join(f"0x{a:09X}..0x{a+s:09X} (0x{s:X})" for a, s in ranges)
                print(f"  {c['name']:<40} {rstr}  {compat}")
            elif "size" in c["props"]:
                sz = int.from_bytes(c["props"]["size"], "big")
                al = int.from_bytes(c["props"]["alignment"], "big") if "alignment" in c["props"] else 0
                ar = decode_cells(c["props"]["alloc-ranges"], rac, rsc) if "alloc-ranges" in c["props"] else []
                ar_s = ", ".join(f"0x{a:X}..0x{a+s:X}" for a, s in ar)
                print(f"  {c['name']:<40} dynamic size=0x{sz:X} align=0x{al:X} range=[{ar_s}]  {compat}")
            else:
                print(f"  {c['name']:<40} {compat}")

    # Key peripherals
    print("\n--- Key Nodes (walk) ---")
    interesting = ("interrupt-controller", "gic", "timer", "serial", "uart", "mmc", "msdc", "usb", "mtkfb", "fb", "dispsys", "watchdog", "wdt", "pstore", "ramoops", "atf", "tee", "sspm", "scp", "logo", "lcm")

    def walk(node: dict, path: str, pac: int, psc: int) -> None:
        nac = decode_u32(node["props"]["#address-cells"]) if "#address-cells" in node["props"] else pac
        nsc = decode_u32(node["props"]["#size-cells"]) if "#size-cells" in node["props"] else psc
        lname = node["name"].lower()
        compat = decode_strs(node["props"]["compatible"]) if "compatible" in node["props"] else []
        lcompat = " ".join(compat).lower()
        if path != "/" and any(k in lname or k in lcompat for k in interesting):
            if any(x in lname for x in ("gic", "interrupt-controller", "serial@", "uart@", "mmc@", "msdc@", "timer", "watchdog@", "wdt@", "mtkfb", "fb@", "ramoops", "dispsys", "atf", "tee", "sspm", "scp")):
                info = []
                if "reg" in node["props"] and len(node["props"]["reg"]) >= (pac + psc) * 4:
                    regs = decode_cells(node["props"]["reg"], pac, psc)[:3]
                    info.append("reg=" + ",".join(f"0x{a:X}/0x{s:X}" for a, s in regs))
                if "status" in node["props"]:
                    info.append("status=" + ",".join(decode_strs(node["props"]["status"])))
                if compat:
                    info.append("compat=" + compat[0])
                print(f"  {path}: " + "  ".join(info))
        for c in node["children"]:
            cpath = f"{path}{c['name']}" if path == "/" else f"{path}/{c['name']}"
            walk(c, cpath, nac, nsc)

    walk(root, "/", ac, sc)

    cpus = find_child(root, "cpus")
    if cpus:
        cac = decode_u32(cpus["props"]["#address-cells"]) if "#address-cells" in cpus["props"] else 1
        print("\n--- /cpus ---")
        for c in cpus["children"]:
            if c["name"].startswith("cpu@"):
                reg = int.from_bytes(c["props"].get("reg", b""), "big")
                compat = decode_strs(c["props"]["compatible"]) if "compatible" in c["props"] else []
                cfreq = decode_u32(c["props"]["clock-frequency"]) if "clock-frequency" in c["props"] else 0
                em = decode_strs(c["props"]["enable-method"]) if "enable-method" in c["props"] else []
                print(f"  {c['name']:<10} reg=0x{reg:03X}  compat={compat}  freq={cfreq}  enable={em}")


def main() -> int:
    bootimg = pathlib.Path(sys.argv[1])
    out_dir = pathlib.Path(sys.argv[2])
    res = unpack_bootimg(bootimg, out_dir)
    for i, (src, blob) in enumerate(res["dtbs"]):
        print(f"\n================ DTB [{i}] from {src} ================")
        fdt = parse_fdt(blob)
        summarize_fdt(fdt["root"])
    return 0


if __name__ == "__main__":
    sys.exit(main())
