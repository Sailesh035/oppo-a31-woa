#!/bin/bash
set -euo pipefail

SRC_WIN="/mnt/c/Users/Unrealmac/oppo-a31-woa/win10_efi"
PATCH_DIR="$HOME/oppo-a31-woa/wim_patch"
WIM_OUT="$HOME/oppo-a31-woa/boot_cmd.wim"
IMG_LOCAL="$HOME/oppo-a31-woa/winpe_cmd.img"
IMG_WIN="/mnt/c/Users/Unrealmac/oppo-a31-woa/winpe_cmd.img"

mkdir -p "$PATCH_DIR"

printf '[LaunchApps]\r\n%%SYSTEMDRIVE%%\\Windows\\System32\\cmd.exe, "/k %%SYSTEMDRIVE%%\\Windows\\System32\\diag.cmd"\r\n' > "$PATCH_DIR/winpeshl.ini"

cat > "$PATCH_DIR/diag.cmd" << 'EOF'
@echo off
title OPPO A31 WIN10 ARM64
color 1F
mode con: cols=64 lines=40 2>nul
echo =========================================
echo   OPPO A31 (MT6765) - WIN10 ARM64 LIVE!
echo =========================================
ver
echo CPUs: %NUMBER_OF_PROCESSORS%
echo Arch: %PROCESSOR_ARCHITECTURE%
echo ID:   %PROCESSOR_IDENTIFIER%
echo.
echo [CPU]
wmic cpu get Name,NumberOfCores,NumberOfLogicalProcessors /value 2>nul | findstr =
echo.
echo [RAM]
wmic OS get TotalVisibleMemorySize,FreePhysicalMemory /value 2>nul | findstr =
echo.
echo [Disks]
wmic diskdrive get Model,Size /value 2>nul | findstr =
echo.
echo [Volumes]
wmic logicaldisk get Caption,FileSystem,Size /value 2>nul | findstr =
echo.
echo READY AT X:\
EOF
sed -i 's/\r$//; s/$/\r/' "$PATCH_DIR/diag.cmd"

echo "==> winpeshl.ini:"
cat "$PATCH_DIR/winpeshl.ini"

echo "==> Copying original boot.wim to WSL ext4..."
cp -f "$SRC_WIN/sources/boot.wim" "$WIM_OUT"
chmod u+w "$WIM_OUT"

echo "==> Injecting winpeshl.ini and diag.cmd into Index 2..."
printf 'add %s/winpeshl.ini /Windows/System32/winpeshl.ini\nadd %s/diag.cmd /Windows/System32/diag.cmd\n' "$PATCH_DIR" "$PATCH_DIR" > "$PATCH_DIR/cmds.txt"
wimlib-imagex update "$WIM_OUT" 2 < "$PATCH_DIR/cmds.txt"

echo "==> Verifying injected files in Index 2:"
wimdir "$WIM_OUT" 2 | grep -iE 'winpeshl\.ini|diag\.cmd'
ls -lh "$WIM_OUT"

echo "==> Building 580 MiB FAT32 winpe_cmd.img..."
rm -f "$IMG_LOCAL"
truncate -s 580M "$IMG_LOCAL"
mkfs.fat -F 32 -n "WIN10ARM64" -s 8 "$IMG_LOCAL"

export MTOOLS_SKIP_CHECK=1
mmd -i "$IMG_LOCAL" ::/EFI ::/EFI/BOOT ::/EFI/Microsoft ::/EFI/Microsoft/Boot ::/EFI/Microsoft/Boot/resources ::/EFI/Microsoft/Boot/fonts ::/boot ::/sources

mcopy -i "$IMG_LOCAL" "$SRC_WIN/efi/boot/bootaa64.efi" ::/EFI/BOOT/BOOTAA64.EFI
mcopy -i "$IMG_LOCAL" "$SRC_WIN/efi/microsoft/boot/bcd" ::/EFI/Microsoft/Boot/BCD
mcopy -i "$IMG_LOCAL" "$SRC_WIN/efi/microsoft/boot/resources/bootres.dll" ::/EFI/Microsoft/Boot/resources/bootres.dll
mcopy -i "$IMG_LOCAL" "$SRC_WIN/efi/microsoft/boot/fonts/"*.ttf ::/EFI/Microsoft/Boot/fonts/
mcopy -i "$IMG_LOCAL" "$SRC_WIN/boot/boot.sdi" ::/boot/boot.sdi
mcopy -i "$IMG_LOCAL" "$WIM_OUT" ::/sources/boot.wim
mcopy -i "$IMG_LOCAL" "$SRC_WIN/startup.nsh" ::/startup.nsh

echo "==> fsck.vfat check:"
fsck.vfat -n "$IMG_LOCAL"

echo "==> Copying to Windows..."
cp -f "$IMG_LOCAL" "$IMG_WIN"
ls -lh "$IMG_WIN"
echo "==> DONE: winpe_cmd.img READY"
