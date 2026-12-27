#!/bin/bash
set -euo pipefail

BUILD_ROOT="$HOME/oppo-a31-woa/edk2-mt6765"
OUT_WIN="/mnt/c/Users/Unrealmac/oppo-a31-woa"

cd "$BUILD_ROOT"
export PACKAGES_PATH="$PWD/edk2:$PWD/edk2-platforms:$PWD"
export WORKSPACE="$PWD/workspace"
export PYTHON_COMMAND=python3

echo "==> Step 1: Build EDK2 BaseTools"
if [ ! -x edk2/BaseTools/Source/C/bin/GenFv ]; then
  # GCC 15 defaults to C23, which breaks legacy K&R declarations in EDK2 BaseTools (PCCTS antlr/dlg).
  # Provide a tiny host-only wrapper passing -std=gnu17 -Wno-error.
  HOST_WRAP="$(mktemp -d)"
  printf '#!/bin/sh\nexec /usr/bin/gcc -std=gnu17 -Wno-error "$@"\n' > "$HOST_WRAP/gcc"
  printf '#!/bin/sh\nexec /usr/bin/gcc -std=gnu17 -Wno-error "$@"\n' > "$HOST_WRAP/cc"
  chmod +x "$HOST_WRAP/gcc" "$HOST_WRAP/cc"
  PATH="$HOST_WRAP:$PATH" make -j"$(nproc)" -C edk2/BaseTools EXTRA_OPTFLAGS="-Wno-error"
  rm -rf "$HOST_WRAP"
fi

echo "==> Step 2: Check memory map"
python3 tools/check_memory_map.py

echo "==> Step 3: Build BootShim"
cd BootShim
make clean || true
make UEFI_BASE=0x50000000 UEFI_SIZE=0x00200000 CROSS_COMPILE=aarch64-linux-gnu-
rm -f BootShim.elf
cd "$BUILD_ROOT"

echo "==> Step 4: Setup EDK2 environment"
set +u
. edk2/edksetup.sh
set -u

echo "==> Step 5: Build Oppo A31 UEFI (DEBUG, EXTENDED_RAM=TRUE 4GB, SMP=TRUE 8-core)"
GCC5_AARCH64_PREFIX=aarch64-linux-gnu- build \
  -j"$(nproc)" -s -n 0 \
  -a AARCH64 \
  -t GCC5 \
  -b DEBUG \
  -p MT6765Pkg/Devices/oppo_a31.dsc \
  -D MT6765_SMP=TRUE \
  -D EXTENDED_RAM=TRUE \
  -D USE_UART_SERIAL=FALSE \
  -D FB_ADDR=0x7B2B0000 \
  -D FB_STRIDE=736

FD_PATH="workspace/Build/MT6765Pkg/DEBUG_GCC5/FV/MT6765PKG_UEFI.fd"
ls -lh "$FD_PATH" BootShim/BootShim.bin

echo "==> Step 6: Pack boot-uefi-oppo-a31.img (header_version=1, appended DTB)"
cat BootShim/BootShim.bin "$FD_PATH" > workspace/UEFI
gzip -f workspace/UEFI
cat workspace/UEFI.gz blobs/oppo_a31.dtb > workspace/UEFI.gz-dtb

mkbootimg \
  --cmdline "bootopt=64S3,32N2,64N2 androidboot.hardware=mt6765 androidboot.selinux=permissive buildvariant=eng" \
  --kernel workspace/UEFI.gz-dtb \
  --base 0x40078000 \
  --kernel_offset 0x00008000 \
  --ramdisk_offset 0x11A88000 \
  --second_offset 0x00F00000 \
  --tags_offset 0x07808000 \
  --pagesize 2048 \
  --header_version 1 \
  -o boot-uefi-oppo-a31.img

# AOSP mkbootimg zeros ramdisk_addr/second_addr when empty; MTK LK requires valid DRAM addresses.
python3 -c "
import pathlib, struct
p = pathlib.Path('boot-uefi-oppo-a31.img')
d = bytearray(p.read_bytes())
struct.pack_into('<I', d, 20, 0x51B00000)
struct.pack_into('<I', d, 28, 0x40F78000)
p.write_bytes(d)
"

ls -lh boot-uefi-oppo-a31.img
cp -f boot-uefi-oppo-a31.img "$OUT_WIN/boot-uefi-oppo-a31.img"
echo "==> BUILD SUCCEEDED! Copied to $OUT_WIN/boot-uefi-oppo-a31.img"
