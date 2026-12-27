#!/bin/bash
set -euo pipefail

KIT="/mnt/c/Program Files (x86)/Windows Kits/10"
VER="10.0.26100.0"
SRC="/mnt/c/Users/Unrealmac/oppo-a31-woa/mtk_nvt_touch"
OUT="$SRC/out"

mkdir -p "$OUT"
cp -f "$SRC/mtk_nvt_touch.inf" "$OUT/"
cp -f "/mnt/c/Users/Unrealmac/oppo-a31-woa/tp_fw/nvt_hlt.bin" "$OUT/"

echo "==> Compiling mtk_nvt_touch.c (PE32+ ARM64 kernel driver via clang 21)..."
clang -target aarch64-pc-windows-msvc \
  -c -O2 -ffreestanding -fno-stack-protector -fno-strict-aliasing \
  -fms-extensions -fms-compatibility -fms-compatibility-version=19.40 \
  -Wno-pragma-pack -Wno-microsoft-anon-tag -Wno-ignored-attributes \
  -Wno-unknown-pragmas -Wno-incompatible-ms-struct -Wno-macro-redefined \
  -D_ARM64_ -DARM64 -D_WIN64 -DKMDF_VERSION_MAJOR=1 -DKMDF_VERSION_MINOR=15 \
  -DNTDDI_VERSION=0x0A000008 -D_WIN32_WINNT=0x0A00 \
  -isystem "$KIT/Include/$VER/km" \
  -isystem "$KIT/Include/$VER/km/crt" \
  -isystem "$KIT/Include/$VER/shared" \
  -isystem "$KIT/Include/wdf/kmdf/1.15" \
  -o /tmp/mtk_nvt_touch.obj \
  "$SRC/mtk_nvt_touch.c"

cat > /tmp/interlocked_shim.S << 'EOF'
.text
.globl _InterlockedCompareExchange
_InterlockedCompareExchange:
1:
    ldaxr w3, [x0]
    cmp   w3, w2
    b.ne  2f
    stlxr w4, w1, [x0]
    cbnz  w4, 1b
2:
    mov   w0, w3
    ret

.globl _InterlockedExchange
_InterlockedExchange:
1:
    ldaxr w2, [x0]
    stlxr w3, w1, [x0]
    cbnz  w3, 1b
    mov   w0, w2
    ret

.globl _InterlockedDecrement
_InterlockedDecrement:
1:
    ldaxr w1, [x0]
    sub   w1, w1, #1
    stlxr w2, w1, [x0]
    cbnz  w2, 1b
    mov   w0, w1
    ret
EOF
clang -target aarch64-pc-windows-msvc -c -o /tmp/interlocked_shim.obj /tmp/interlocked_shim.S

echo "==> Linking mtk_nvt_touch.sys (ARM64 NATIVE kernel driver via lld-link)..."
lld-link \
  /DRIVER /SUBSYSTEM:NATIVE,10.00 /MACHINE:ARM64 \
  /BASE:0x1C0000000 /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /TSAWARE:NO \
  /ENTRY:FxDriverEntry /NODEFAULTLIB \
  /OUT:"$OUT/mtk_nvt_touch.sys" \
  /tmp/mtk_nvt_touch.obj \
  /tmp/interlocked_shim.obj \
  "$KIT/Lib/$VER/km/arm64/bufferoverflowfastfailk.lib" \
  "$KIT/Lib/$VER/km/arm64/libcntpr.lib" \
  "$KIT/Lib/$VER/km/arm64/ntoskrnl.lib" \
  "$KIT/Lib/$VER/km/arm64/hal.lib" \
  "$KIT/Lib/$VER/km/arm64/wmilib.lib" \
  "$KIT/Lib/$VER/km/arm64/vhfkm.lib" \
  "$KIT/Lib/wdf/kmdf/arm64/1.15/WdfDriverEntry.lib" \
  "$KIT/Lib/wdf/kmdf/arm64/1.15/WdfLdr.lib"

echo "==> Fixing PE32+ section flags (unique .wdfd + NOT_PAGED, matching inbox vhf.sys)..."
python3 - "$OUT/mtk_nvt_touch.sys" << 'PYEOF'
import struct, sys
p = sys.argv[1]
d = bytearray(open(p, 'rb').read())
pe = struct.unpack_from('<I', d, 0x3C)[0]
nsec = struct.unpack_from('<H', d, pe+6)[0]
optsz = struct.unpack_from('<H', d, pe+20)[0]
opt = pe + 24
sec_off = opt + optsz
seen_data = 0
for i in range(nsec):
    off = sec_off + i * 40
    nm = bytes(d[off:off+8]).rstrip(b'\x00')
    chars = struct.unpack_from('<I', d, off+36)[0]
    if nm == b'.data':
        seen_data += 1
        if seen_data > 1:
            d[off:off+8] = b'.wdfd\x00\x00\x00'
            chars |= 0x80000000 # writable for WDF bind info
    if nm in (b'.text', b'.rdata', b'.data', b'.pdata'):
        chars |= 0x08000000 # IMAGE_SCN_MEM_NOT_PAGED
    struct.pack_into('<I', d, off+36, chars)
# Clear checksum field & recompute PE checksum
struct.pack_into('<I', d, opt+64, 0)
csum = 0
pad = d + (b'\x00' if len(d) % 2 else b'')
for i in range(0, len(pad), 2):
    csum += pad[i] | (pad[i+1] << 8)
    csum = (csum & 0xFFFF) + (csum >> 16)
csum = (csum & 0xFFFF) + (csum >> 16) + len(d)
struct.pack_into('<I', d, opt+64, csum)
open(p, 'wb').write(d)
print(f'Patched PE32+ sections & checksum={csum:#x}')
PYEOF

ls -lh "$OUT/mtk_nvt_touch.sys"
file "$OUT/mtk_nvt_touch.sys"
echo "==> BUILD SUCCEEDED!"
