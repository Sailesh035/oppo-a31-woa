# Oppo A31 (MT6765) Windows 10 ARM64 Touch Driver (`mtk_nvt_touch.sys`)

KMDF + Virtual HID Framework (`vhf.sys`) driver for the verified **Novatek `NF_NT36525B` (HLT)** SPI touchscreen on `spi3@11013000`.

## Prerequisites (not yet installed on this PC)
1. **MSVC ARM64 build tools** — open Visual Studio Installer → Modify **Visual Studio Community** → Individual components → check **MSVC ARM64/ARM64EC build tools (Latest)**.
2. **Windows Driver Kit (WDK) `10.0.26100.0`** (matches your installed Windows SDK `10.0.26100.0`):
   ```powershell
   winget install Microsoft.WindowsWDK.10.0.26100
   ```

## Build
```cmd
C:\Users\Unrealmac\oppo-a31-woa\mtk_nvt_touch\build_driver.cmd
```
Produces `out\mtk_nvt_touch.sys`, `out\mtk_nvt_touch.inf`, `out\mtk_nvt_touch.cat`, and `out\nvt_hlt.bin`.

## Load in WinPE / Windows 10 ARM64
1. Enable test-signing in `win10_efi\efi\microsoft\boot\bcd` (run in an **Administrator** PowerShell/CMD):
   ```cmd
   bcdedit /store C:\Users\Unrealmac\oppo-a31-woa\win10_efi\efi\microsoft\boot\bcd /set {default} testsigning on
   bcdedit /store C:\Users\Unrealmac\oppo-a31-woa\win10_efi\efi\microsoft\boot\bcd /set {default} nointegritychecks on
   ```
2. Flash UEFI **v23** (adds `ACPI\NVT3652` `Device (TCHP)` to `Dsdt.asl`).
3. Put `out\*` into `boot.wim` (`\Windows\System32\mtk_nvt_touch\`) and run `drvload X:\Windows\System32\mtk_nvt_touch\mtk_nvt_touch.inf` from `diag.cmd`.
