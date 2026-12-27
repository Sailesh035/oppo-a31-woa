# Oppo A31 (CPH2015 / OP4C7D / MT6765) — Windows 10 ARM64 Porting Guide

This tree extends `xiaomi-blossom-dev/edk2-mt6765` with an **Oppo A31 (2020)** platform target (`MT6765Pkg/Devices/oppo_a31.dsc`), fixed MT6765 ACPI/GICv3/Timer tables, a non-overlapping DRAM memory map, stride-aware framebuffer drivers, and dump/verification utilities.

> **Reality check:** Booting to **UEFI Shell** is the realistic first milestone. Booting **WinPE ARM64 RAMDisk** comes next. Running **full desktop Windows 10 ARM64** from internal storage requires Windows ARM64 KMDF/WDDM drivers that do not currently exist for MT6765 (eMMC `MSDC0`, PowerVR GE8320, USB, touch, audio, Wi-Fi, PMIC).

---

## What Was Fixed vs Upstream `edk2-mt6765`

| Area | Upstream issue | Fix in this port |
| --- | --- | --- |
| `DeviceMemoryMap.h` | `HLOS 1` overlapped `ATF Reserved` (`0x47D80000..0x47DD0000`) and missed Oppo A31 pstore regions | Split around `ram_console` (`0x47C80000`), `pstore` (`0x47C90000`), `minirdump` (`0x47D70000`) from stock `boot.img` DTB + `ATF Reserved` + gated `EXTENDED_RAM` |
| `build_oppo_a31.sh` | Upstream `build.sh` used `header_version 2`, wrong `second_offset 0x00e88000`, separate `--dtb` | Matched stock `boot.img`: `header_version 1`, `pagesize 2048`, `second_offset 0x00F00000`, empty ramdisk, DTB (`blobs/oppo_a31.dtb`) appended to `UEFI.gz` |
| `MT6765Pkg.dsc` | Missing `PcdGicRedistributorsBase` (defaulted to `0`); timer PPIs wrong (`0x12`/`0x13`) | Set GICv3 `GICD=0x0C000000`, `GICR=0x0C100000`, GSIVs `29/30/27/26` (from `mt6765.dtsi`), `PcdWatchdogCount=0` |
| `Madt.aslc` | ACPI 5.0 header with GICv3 structs, `GICR` length `0x100000` | ACPI 6.0 header, `GICR` length `0x00200000`, clean 1-core / 8-core (`MPIDR 0x000..0x003, 0x100..0x103`) |
| `Gtdt.aslc` / `Dsdt.asl` | Leftover ARM Juno names & macros | Clean MT6765 GTDT (`PlatformTimerCount=0`) and `CLU0`/`CLU1` Oppo A31 DSDT |
| `SimpleFbDxe` & `FrameBufferSerialPortLib` | Hardcoded RGB format & unaligned `720` width | Added `PcdMipiFrameBufferUseBgra=TRUE` and `PcdMipiFrameBufferStride=736` (`ALIGN_TO_32(720)`) |
| `SmbiosPlatformDxe.c` | Claimed Google Pixel 3 XL / Cortex-A57 / 8 GB DDR3 | Updated to OPPO A31 (CPH2015) / MT6765 Cortex-A53 / 4 GB |
| `firstrun.sh` | Wrong `../edk2/BaseTools` path | Fixed to `edk2/BaseTools` |

---

## Step 1 — Mandatory Phone Backup (BEFORE Flashing Anything)

On your PC, install `mtkclient` + MediaTek USB drivers + UsbDk, boot the Oppo A31 into BROM mode, and **back up everything critical**:

```bash
python mtk r boot,recovery,dtbo,vbmeta,lk,preloader,nvram,nvdata,persist backup_oppo_a31/
```

Also collect the device's real memory map and framebuffer parameters (via ADB/root shell if available):

```bash
adb shell "cat /proc/iomem" > oppo_a31_iomem.txt
adb shell "dmesg" > oppo_a31_dmesg.txt
```

Inspect them with the included helper:

```bash
python3 tools/extract_mtk_params.py \
  --bootimg backup_oppo_a31/boot.img \
  --iomem oppo_a31_iomem.txt \
  --log oppo_a31_dmesg.txt
```

Verify every `TODO_VERIFY_FROM_DUMP` line in `MT6765Pkg/Include/Configuration/DeviceMemoryMap.h` (`ATF`, `SPM`, `Display Reserved`, `TEE`, `SSPM`, `SCP`, plus any Oppo-specific `ramoops`/modem regions) before enabling `--extended-ram`.

---

## Step 2 — Build Prerequisites (Ubuntu / WSL2)

Inside Linux or WSL2 (Ubuntu 22.04/24.04 recommended):

```bash
sudo apt update
sudo apt install -y build-essential uuid-dev iasl git python3 nasm \
  gcc-aarch64-linux-gnu g++-aarch64-linux-gnu device-tree-compiler \
  abootimg mkbootimg gzip
```

Clone Tianocore dependencies inside `edk2-mt6765/`:

```bash
cd edk2-mt6765
git clone https://github.com/tianocore/edk2.git --recursive -b edk2-stable202302
git clone https://github.com/tianocore/edk2-platforms.git
chmod +x firstrun.sh build_bootshim.sh build_oppo_a31.sh
./firstrun.sh
```

Replace `blobs/dtb` with your **dumped stock Oppo A31 DTB** (extracted from `backup_oppo_a31/boot.img` with `unpack_bootimg`).

---

## Step 3 — Progressive Bring-Up Builds

1. **Stage 1 — Safe 1-core UEFI Shell (default):**
   ```bash
   ./build_oppo_a31.sh --dtb path/to/oppo_a31.dtb
   ```
   Test first with temporary boot (never overwrite stock `boot` on your first try if fastboot boot is supported):
   ```bash
   fastboot boot boot-uefi-oppo-a31.img
   ```
   If the screen is sheared diagonally, try `--stride 720`. If blank, pass the exact framebuffer address from `dmesg`/`lk` via `--fb 0xXXXXXXXX`. For hardware UART logs (pinout on PCB), add `--uart`.

2. **Stage 2 — Verify RAM Map + Enable Extended RAM (required for WinPE/Windows):**
   Only after updating `DeviceMemoryMap.h` to match `oppo_a31_iomem.txt`:
   ```bash
   python3 tools/check_memory_map.py
   ./build_oppo_a31.sh --extended-ram --dtb path/to/oppo_a31.dtb
   ```

3. **Stage 3 — Enable All 8 Cortex-A53 Cores:**
   ```bash
   ./build_oppo_a31.sh --extended-ram --smp --dtb path/to/oppo_a31.dtb
   ```

---

## Step 4 — Testing Windows 10 ARM64 (WinPE RAMDisk First)

Because MT6765 has **no** Windows ARM64 eMMC (`MSDC0`) driver, the first Windows milestone is booting a **minimal Windows 10 ARM64 WinPE RAMDisk** over UEFI (loaded from a RAMDisk/virtual block device or an added USB/SD driver):

1. Obtain a legal Windows 10 ARM64 ISO (e.g., Windows 10 21H2/22H2 ARM64 via UUP dump).
2. Extract `EFI/BOOT/BOOTAA64.EFI`, `EFI/MICROSOFT/BOOT/BCD`, and `sources/boot.wim`.
3. Create a small FAT32 image containing `\EFI\BOOT\BOOTAA64.EFI`, `\EFI\Microsoft\Boot\BCD` (with `testsigning on`, `nointegritychecks on`, `debug off`), and `\sources\boot.wim`.
4. To boot without eMMC, either:
   - Embed/register the FAT image as a UEFI `EFI_BLOCK_IO_PROTOCOL` RAMDisk DXE driver inside `MT6765Pkg.fdf`, **or**
   - Port an MT6765 `MSDC0` (eMMC) DXE driver for UEFI **and** a Windows ARM64 KMDF driver for Windows itself.

---

## Hardware Driver Gap List (What Still Needs Writing for Full Windows)

- **eMMC / Storage:** MediaTek `MSDC0` (`0x11230000`) — UEFI DXE + Windows StorPort miniport
- **GPU / Display:** IMG PowerVR GE8320 — Windows WDDM driver (display-only GOP fallback works via `SimpleFbDxe` if `BOOTAA64.EFI` inherits framebuffer)
- **USB:** MediaTek MUSB/SSUSB — UEFI Host/Device + Windows xHCI/role-switch driver
- **Touchscreen / Keys / Audio / Wi-Fi / BT / Modem / PMIC:** Device-specific ACPI bindings + Windows KMDF drivers
