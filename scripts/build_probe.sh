#!/bin/bash
set -euo pipefail
WORK="$HOME/oppo-a31-woa/probe"
mkdir -p "$WORK"
cp /mnt/c/Users/Unrealmac/oppo-a31-woa/test_alive.S "$WORK/test_alive.S"
sed -i 's/\r$//' "$WORK/test_alive.S"
cd "$WORK"

# Note: remove redundant store to OVL register before assembling
sed -i '/keep intact? no, read-only/d' test_alive.S

aarch64-linux-gnu-gcc -nostdlib -nostartfiles -ffreestanding -c test_alive.S -o test_alive.o
aarch64-linux-gnu-ld -Ttext=0x0 -o test_alive.elf test_alive.o
aarch64-linux-gnu-objcopy -O binary test_alive.elf test_alive.bin
ls -lh test_alive.bin

gzip -f -c test_alive.bin > test_alive.gz
cat test_alive.gz "$HOME/oppo-a31-woa/edk2-mt6765/blobs/oppo_a31.dtb" > test_alive.gz-dtb

mkbootimg \
  --cmdline "bootopt=64S3,32N2,64N2 androidboot.hardware=mt6765 androidboot.selinux=permissive buildvariant=eng" \
  --kernel test_alive.gz-dtb \
  --base 0x40078000 \
  --kernel_offset 0x00008000 \
  --ramdisk_offset 0x11A88000 \
  --second_offset 0x00F00000 \
  --tags_offset 0x07808000 \
  --pagesize 2048 \
  --header_version 1 \
  -o test_alive.img

python3 -c "
import pathlib, struct
p = pathlib.Path('test_alive.img')
d = bytearray(p.read_bytes())
struct.pack_into('<I', d, 20, 0x51B00000)
struct.pack_into('<I', d, 28, 0x40F78000)
p.write_bytes(d)
"
cp -f test_alive.img /mnt/c/Users/Unrealmac/oppo-a31-woa/test_alive.img
ls -lh /mnt/c/Users/Unrealmac/oppo-a31-woa/test_alive.img
echo "PROBE READY"
