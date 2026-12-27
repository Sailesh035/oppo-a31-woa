#!/bin/bash
set -euo pipefail
SRC="/mnt/c/Users/Unrealmac/oppo-a31-woa/win10_efi"
OUT_LOCAL="$HOME/oppo-a31-woa/winpe_boot.img"
OUT_WIN="/mnt/c/Users/Unrealmac/oppo-a31-woa/winpe_boot.img"

echo "==> Creating 580 MiB FAT32 WinPE EFI image (WITH Microsoft Boot Fonts!)..."
rm -f "$OUT_LOCAL"
truncate -s 580M "$OUT_LOCAL"
mkfs.fat -F 32 -n "WIN10ARM64" -s 8 "$OUT_LOCAL"

export MTOOLS_SKIP_CHECK=1
mmd -i "$OUT_LOCAL" ::/EFI ::/EFI/BOOT ::/EFI/Microsoft ::/EFI/Microsoft/Boot ::/EFI/Microsoft/Boot/resources ::/EFI/Microsoft/Boot/fonts ::/boot ::/sources

mcopy -i "$OUT_LOCAL" "$SRC/efi/boot/bootaa64.efi" ::/EFI/BOOT/BOOTAA64.EFI
mcopy -i "$OUT_LOCAL" "$SRC/efi/microsoft/boot/bcd" ::/EFI/Microsoft/Boot/BCD
mcopy -i "$OUT_LOCAL" "$SRC/efi/microsoft/boot/resources/bootres.dll" ::/EFI/Microsoft/Boot/resources/bootres.dll
mcopy -i "$OUT_LOCAL" "$SRC/efi/microsoft/boot/fonts/"*.ttf ::/EFI/Microsoft/Boot/fonts/
mcopy -i "$OUT_LOCAL" "$SRC/boot/boot.sdi" ::/boot/boot.sdi
mcopy -i "$OUT_LOCAL" "$SRC/sources/boot.wim" ::/sources/boot.wim
mcopy -i "$OUT_LOCAL" "$SRC/startup.nsh" ::/startup.nsh

echo "==> Verifying FAT32 contents:"
mdir -i "$OUT_LOCAL" -/ ::/EFI/Microsoft/Boot/fonts/
mdir -i "$OUT_LOCAL" ::/

cp -f "$OUT_LOCAL" "$OUT_WIN"
ls -lh "$OUT_WIN"
echo "==> WINPE FAT32 IMAGE (WITH FONTS) READY"
