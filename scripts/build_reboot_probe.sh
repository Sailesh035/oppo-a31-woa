#!/bin/bash
set -euo pipefail
WORK="$HOME/oppo-a31-woa/probe_rst"
mkdir -p "$WORK"
cp /mnt/c/Users/Unrealmac/oppo-a31-woa/test_reboot_only.S "$WORK/test_reboot_only.S"
sed -i 's/\r$//' "$WORK/test_reboot_only.S"
cd "$WORK"

aarch64-linux-gnu-gcc -nostdlib -nostartfiles -ffreestanding -c test_reboot_only.S -o test_reboot_only.o
aarch64-linux-gnu-ld -Ttext=0x0 -o test_reboot_only.elf test_reboot_only.o
aarch64-linux-gnu-objcopy -O binary test_reboot_only.elf test_reboot_only.bin
gzip -f -c test_reboot_only.bin > test_reboot_only.gz
cat test_reboot_only.gz "$HOME/oppo-a31-woa/edk2-mt6765/blobs/oppo_a31.dtb" > test_reboot_only.gz-dtb

mkbootimg \
  --cmdline "bootopt=64S3,32N2,64N2 androidboot.hardware=mt6765 androidboot.selinux=permissive buildvariant=eng" \
  --kernel test_reboot_only.gz-dtb \
  --base 0x40078000 \
  --kernel_offset 0x00008000 \
  --ramdisk_offset 0x11A88000 \
  --second_offset 0x00F00000 \
  --tags_offset 0x07808000 \
  --pagesize 2048 \
  --header_version 1 \
  -o test_reboot_only.img

python3 -c "
import pathlib, struct
p = pathlib.Path('test_reboot_only.img')
d = bytearray(p.read_bytes())
struct.pack_into('<I', d, 20, 0x51B00000)
struct.pack_into('<I', d, 28, 0x40F78000)
p.write_bytes(d)
"
cp -f test_reboot_only.img /mnt/c/Users/Unrealmac/oppo-a31-woa/test_reboot_only.img
ls -lh /mnt/c/Users/Unrealmac/oppo-a31-woa/test_reboot_only.img
echo "REBOOT PROBE READY"
