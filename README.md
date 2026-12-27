# Oppo A31 (CPH2015 / MT6765) — Windows 10 ARM64 Port

Experimental UEFI (EDK2) and Windows 10 IoT Enterprise LTSC 2021 ARM64 (`10.0.19041.1288`) bring-up for the **Oppo A31 (2020 — `CPH2015` / `OP4C7D` / project `19581`, MediaTek MT6765 Helio P35)**.

> **No proprietary files included:** Windows images, stock firmware dumps, device DTBs, touch firmware binaries (`nvt_hlt.bin`), and signing certificates are intentionally excluded.

## Current Status (Verified on Real Hardware)

- **UEFI (EDK2 `MT6765Pkg`)**: Boots cleanly via patched fastboot (`header_version=1`).
- **Display**: Crisp, artifact-free framebuffer output in both `Windows Setup` and `cmd.exe`:
  - Fixed upstream `FrameBufferBltLib` bug (`BytesPerPixel = 5` -> `4`).
  - Fixed `DISP_OVL0` stale overlay alpha/layer blending in `PrePi.c` (`AEN=0`, `SKEN=0`, `DKEN=0`, `APHA=0xFF`, `SRC_CON=(1 << Layer)`).
- **Windows 10 ARM64 WinPE**: Boots live (`Microsoft Windows [Version 10.0.19041.1288]`, `CPUs: 4`, `4 GB RAM`, ARMv8 Cortex-A53).
  - 8-core SMP `MADT`/`DSDT` tables (`CLU0/CPU0..3`, `CLU1/CPU4..7`) boot without BSOD; Cluster 1 bring-up is still pending.
- **Touchscreen (Novatek `NF_NT36525B`, `HLT` panel on `spi3@11013000`)**:
  - **UEFI live touch works** (`v22`) after clamping SPI3 writes to Novatek's 128-byte (`0x80`) page boundary.
  - **Windows 10 ARM64 live touch WORKS** (`mtk_nvt_touch.sys` v2) — native ARM64 KMDF + VHF multi-touch driver cross-compiled with `clang` + `lld-link` against WDK `10.0.26100.0`, test-signed, bound to `ACPI\NVT3652\0` (`Status: Started`), exposing `HID-compliant touch screen` (`Confidence` + `Scan Time` descriptor, 100 Hz SPI3 polling of `0x21C00`).

## Repository Layout

- [`edk2-mt6765/`](edk2-mt6765/) — Extended EDK2 platform port based on [`xiaomi-blossom-dev/edk2-mt6765`](https://github.com/xiaomi-blossom-dev/edk2-mt6765) (see [`OPPO_A31_PORTING_GUIDE.md`](edk2-mt6765/OPPO_A31_PORTING_GUIDE.md)).
  - `MT6765Pkg/Devices/oppo_a31.dsc` — Oppo A31 platform config (`SMP`, `EXTENDED_RAM`).
  - `MT6765Pkg/PrePi/PrePi.c` — `DISP_OVL0` fix and bring-up support.
  - `MT6765Pkg/AcpiTables/Dsdt.asl` — `CLU0`/`CLU1` CPUs and `ACPI\NVT3652` (`Device (TCHP)`).
  - `MT6765Pkg/Library/PlatformBootManagerLib/PlatformBm.c` — fast `nvt_hlt.bin` SPI3 pre-load.
- [`mtk_nvt_touch/`](mtk_nvt_touch/) — Windows 10 ARM64 KMDF + Virtual HID Framework (`vhf.sys`) driver for `NT36525B`.
  - `mtk_nvt_touch.c`, `mtk_nvt_touch.inf`, `build_clang_wsl.sh`, `build_driver.cmd`.
  - `out/` — test-signed built artifacts (`mtk_nvt_touch.sys`, `.inf`, `.cat`; supply your own `nvt_hlt.bin`).
- [`prebuilt/`](prebuilt/) — built Oppo A31 UEFI boot image (`boot-uefi-oppo-a31.img`) and early boot assembly probes (`test_alive.img`, `test_reboot_only.img`).
- [`scripts/`](scripts/) — WSL/PowerShell helper scripts for building WinPE test images, inspecting ISO/DTB, and early boot probes.

## Key Hardware Notes (MT6765 / Oppo A31 `19581`)

- `DISP_OVL0`: `0x1400B000` (`SRC_CON` `+0x02C`, `L0_CON` `+0x030`).
- `SPI3`: `0x11013000` (`GIC_SPI 129`, `CLK_IFR_SPI3 = 56`, `infracfg_ao = 0x10001000`).
- `GPIO`: `0x10005000` (`21..24` = SPI3 `FUNC 1`, `178` = `TP_RST`, `0` = `TP_IRQ` active low; **do not touch `GPIO 45` (`LCD_RST`)**).
- `NT36525B` SPI writes must be clamped to `0x80` (128-byte) page boundaries; reads include 1 dummy byte.

## Build Overview

1. **UEFI (`edk2-mt6765`)**: Follow [`edk2-mt6765/OPPO_A31_PORTING_GUIDE.md`](edk2-mt6765/OPPO_A31_PORTING_GUIDE.md) using your own dumped stock DTB (`blobs/oppo_a31.dtb`).
2. **Touch Driver (`mtk_nvt_touch`)**: See [`mtk_nvt_touch/README.md`](mtk_nvt_touch/README.md) (MSVC ARM64) or run `mtk_nvt_touch/build_clang_wsl.sh` in WSL with `clang`, `lld-link`, and WDK `10.0.26100.0`.
3. **WinPE Test Image**: Supply your own legal Windows 10 ARM64 ISO files (`boot.wim`, `bcd` with `testsigning on` & `nointegritychecks on`) and your extracted `nvt_hlt.bin`, then run `scripts/build_winpe_touch.sh`.

## Known Gaps (Full Desktop Windows)

MT6765 still lacks Windows 10 ARM64 kernel drivers for:
- eMMC storage (`MSDC0` StorPort)
- GPU acceleration (PowerVR GE8320 WDDM)
- USB host/device (MUSB/SSUSB)
- Wi-Fi / Bluetooth / Audio / Modem / PMIC

## Credits

- Based on [`xiaomi-blossom-dev/edk2-mt6765`](https://github.com/xiaomi-blossom-dev/edk2-mt6765) and Tianocore EDK2.
