#!/bin/bash
set -euo pipefail

SRC_WIN="/mnt/c/Users/Unrealmac/oppo-a31-woa/win10_efi"
DRV_OUT="/mnt/c/Users/Unrealmac/oppo-a31-woa/mtk_nvt_touch/out"
PATCH_DIR="$HOME/oppo-a31-woa/wim_patch"
WIM_OUT="$HOME/oppo-a31-woa/boot_touch.wim"
IMG_LOCAL="$HOME/oppo-a31-woa/winpe_touch.img"
IMG_WIN="/mnt/c/Users/Unrealmac/oppo-a31-woa/winpe_touch.img"

mkdir -p "$PATCH_DIR"

printf '[LaunchApps]\r\n%%SYSTEMDRIVE%%\\Windows\\System32\\cmd.exe, "/k %%SYSTEMDRIVE%%\\Windows\\System32\\diag.cmd"\r\n' > "$PATCH_DIR/winpeshl.ini"

cat > "$PATCH_DIR/diag.cmd" << 'EOF'
@echo off
title OPPO A31 WIN10 ARM64 TOUCH
color 1F
mode con: cols=72 lines=52 2>nul
echo === OPPO A31 (MT6765) TOUCH v2 ===
drvload X:\Windows\System32\mtk_nvt_touch\mtk_nvt_touch.inf
echo drvload exit=%ERRORLEVEL%
ping -n 3 127.0.0.1 >nul
echo.
echo [MtkNvtDiag - BEFORE TOUCH]
reg query HKLM\SOFTWARE\MtkNvtDiag
echo.
echo [Touch/drag screen for 3 sec, then wait...]
ping -n 6 127.0.0.1 >nul
echo [MtkNvtDiag - AFTER TOUCH]
reg query HKLM\SOFTWARE\MtkNvtDiag
echo.
echo [Type "reg query HKLM\SOFTWARE\MtkNvtDiag" to re-check]
EOF
sed -i 's/\r$//; s/$/\r/' "$PATCH_DIR/diag.cmd"

echo "==> Copying original boot.wim to WSL ext4..."
cp -f "$SRC_WIN/sources/boot.wim" "$WIM_OUT"
chmod u+w "$WIM_OUT"

echo "==> Injecting winpeshl.ini, diag.cmd, and mtk_nvt_touch driver into Index 2..."
cat > "$PATCH_DIR/cmds_touch.txt" << EOF
add $PATCH_DIR/winpeshl.ini /Windows/System32/winpeshl.ini
add $PATCH_DIR/diag.cmd /Windows/System32/diag.cmd
add $DRV_OUT/mtk_nvt_touch.sys /Windows/System32/mtk_nvt_touch/mtk_nvt_touch.sys
add $DRV_OUT/mtk_nvt_touch.inf /Windows/System32/mtk_nvt_touch/mtk_nvt_touch.inf
add $DRV_OUT/mtk_nvt_touch.cat /Windows/System32/mtk_nvt_touch/mtk_nvt_touch.cat
add $DRV_OUT/nvt_hlt.bin /Windows/System32/mtk_nvt_touch/nvt_hlt.bin
add $DRV_OUT/nvt_hlt.bin /Windows/System32/drivers/nvt_hlt.bin
EOF
wimlib-imagex update "$WIM_OUT" 2 < "$PATCH_DIR/cmds_touch.txt"

echo "==> Verifying injected driver files:"
wimdir "$WIM_OUT" 2 | grep -iE 'mtk_nvt_touch|nvt_hlt|diag\.cmd|winpeshl\.ini'

echo "==> Building 580 MiB FAT32 winpe_touch.img..."
rm -f "$IMG_LOCAL"
truncate -s 580M "$IMG_LOCAL"
mkfs.fat -F 32 -n "WIN10ARM64" -s 8 "$IMG_LOCAL"

export MTOOLS_SKIP_CHECK=1
mmd -i "$IMG_LOCAL" ::/EFI ::/EFI/BOOT ::/EFI/Microsoft ::/EFI/Microsoft/Boot ::/EFI/Microsoft/Boot/resources ::/EFI/Microsoft/Boot/fonts ::/boot ::/sources ::/tp_fw

mcopy -i "$IMG_LOCAL" "$SRC_WIN/efi/boot/bootaa64.efi" ::/EFI/BOOT/BOOTAA64.EFI
mcopy -i "$IMG_LOCAL" "$SRC_WIN/efi/microsoft/boot/bcd" ::/EFI/Microsoft/Boot/BCD
mcopy -i "$IMG_LOCAL" "$SRC_WIN/efi/microsoft/boot/resources/bootres.dll" ::/EFI/Microsoft/Boot/resources/bootres.dll
mcopy -i "$IMG_LOCAL" "$SRC_WIN/efi/microsoft/boot/fonts/"*.ttf ::/EFI/Microsoft/Boot/fonts/
mcopy -i "$IMG_LOCAL" "$SRC_WIN/boot/boot.sdi" ::/boot/boot.sdi
mcopy -i "$IMG_LOCAL" "$WIM_OUT" ::/sources/boot.wim
mcopy -i "$IMG_LOCAL" "$SRC_WIN/startup.nsh" ::/startup.nsh
mcopy -i "$IMG_LOCAL" /mnt/c/Users/Unrealmac/oppo-a31-woa/tp_fw/nvt_boe.bin ::/tp_fw/nvt_boe.bin
mcopy -i "$IMG_LOCAL" /mnt/c/Users/Unrealmac/oppo-a31-woa/tp_fw/nvt_djn.bin ::/tp_fw/nvt_djn.bin
mcopy -i "$IMG_LOCAL" /mnt/c/Users/Unrealmac/oppo-a31-woa/tp_fw/nvt_hlt.bin ::/tp_fw/nvt_hlt.bin

echo "==> fsck.vfat check:"
fsck.vfat -n "$IMG_LOCAL"

cp -f "$IMG_LOCAL" "$IMG_WIN"
ls -lh "$IMG_WIN"
echo "==> DONE: winpe_touch.img READY"
