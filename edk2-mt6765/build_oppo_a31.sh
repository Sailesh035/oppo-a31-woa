#!/bin/bash
# Build EDK2 UEFI firmware image for Oppo A31 (CPH2015 / OP4C7D / MT6765)
# Boot header offsets & DTB packing match stock Android 9 boot.img (header_version=1).
set -euo pipefail

TARGET="DEBUG"
MT6765_SMP="FALSE"
EXTENDED_RAM="FALSE"
USE_UART_SERIAL="FALSE"
FB_ADDR="0x7C2D4800"
FB_STRIDE="736"
DTB_PATH="blobs/oppo_a31.dtb"
RAMDISK_PATH=""
OUT_IMG="boot-uefi-oppo-a31.img"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --release)       TARGET="RELEASE"; shift ;;
    --debug)         TARGET="DEBUG"; shift ;;
    --smp)           MT6765_SMP="TRUE"; shift ;;
    --extended-ram)  EXTENDED_RAM="TRUE"; shift ;;
    --uart)          USE_UART_SERIAL="TRUE"; shift ;;
    --fb)            FB_ADDR="$2"; shift 2 ;;
    --stride)        FB_STRIDE="$2"; shift 2 ;;
    --dtb)           DTB_PATH="$2"; shift 2 ;;
    --ramdisk)       RAMDISK_PATH="$2"; shift 2 ;;
    --out)           OUT_IMG="$2"; shift 2 ;;
    -h|--help)
      echo "Usage: $0 [--release|--debug] [--smp] [--extended-ram] [--uart]"
      echo "          [--fb 0xADDR] [--stride 720|736] [--dtb FILE] [--ramdisk FILE] [--out IMG]"
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

echo "==> Oppo A31 (MT6765) UEFI build config:"
echo "    TARGET=$TARGET  SMP=$MT6765_SMP  EXTENDED_RAM=$EXTENDED_RAM  UART=$USE_UART_SERIAL"
echo "    FB_ADDR=$FB_ADDR  FB_STRIDE=$FB_STRIDE  DTB=$DTB_PATH  OUT=$OUT_IMG"

python3 tools/check_memory_map.py

. build_common.sh
./build_bootshim.sh

GCC5_AARCH64_PREFIX=aarch64-linux-gnu- build \
  -j"$(nproc)" -s -n 0 \
  -a AARCH64 \
  -t GCC5 \
  -b "$TARGET" \
  -p MT6765Pkg/Devices/oppo_a31.dsc \
  -D "MT6765_SMP=$MT6765_SMP" \
  -D "EXTENDED_RAM=$EXTENDED_RAM" \
  -D "USE_UART_SERIAL=$USE_UART_SERIAL" \
  -D "FB_ADDR=$FB_ADDR" \
  -D "FB_STRIDE=$FB_STRIDE"

FD_PATH="workspace/Build/MT6765Pkg/${TARGET}_GCC5/FV/MT6765PKG_UEFI.fd"
cat BootShim/BootShim.bin "$FD_PATH" > workspace/UEFI
gzip -f workspace/UEFI

# Stock Oppo A31 boot.img is header_version=1 with the DTB appended to kernel.gz
cat workspace/UEFI.gz "$DTB_PATH" > workspace/UEFI.gz-dtb

RAMDISK_ARGS=()
if [[ -n "$RAMDISK_PATH" ]]; then
  RAMDISK_ARGS=(--ramdisk "$RAMDISK_PATH")
fi

mkbootimg \
  --cmdline "bootopt=64S3,32N2,64N2 androidboot.hardware=mt6765 androidboot.selinux=permissive buildvariant=eng" \
  --kernel workspace/UEFI.gz-dtb \
  "${RAMDISK_ARGS[@]}" \
  --base 0x40078000 \
  --kernel_offset 0x00008000 \
  --ramdisk_offset 0x11A88000 \
  --second_offset 0x00F00000 \
  --tags_offset 0x07808000 \
  --pagesize 2048 \
  --header_version 1 \
  -o "$OUT_IMG"

# AOSP mkbootimg zeros ramdisk_addr/second_addr when empty; MTK LK requires valid DRAM addresses.
python3 -c "
import pathlib, struct
p = pathlib.Path('$OUT_IMG')
d = bytearray(p.read_bytes())
struct.pack_into('<I', d, 20, 0x51B00000)
struct.pack_into('<I', d, 28, 0x40F78000)
p.write_bytes(d)
"

echo "==> Built: $OUT_IMG (note: stock boot.img uses AVB 2.0; disable vbmeta check before flashing)"
