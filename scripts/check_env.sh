#!/bin/bash
echo "=== CPU / Disk ==="
nproc
df -h ~ /mnt/c
echo "=== Tools ==="
for t in git make gcc g++ aarch64-linux-gnu-gcc iasl nasm python3 mkbootimg gzip flex bison; do
  if command -v "$t" >/dev/null 2>&1; then
    echo "OK: $t -> $(command -v "$t")"
  else
    echo "MISSING: $t"
  fi
done
echo "=== Packages ==="
for p in uuid-dev build-essential acpica-tools gcc-aarch64-linux-gnu g++-aarch64-linux-gnu mkbootimg; do
  if dpkg -s "$p" >/dev/null 2>&1; then
    echo "PKG OK: $p"
  else
    echo "PKG MISSING: $p"
  fi
done
echo "=== Existing build dirs ==="
ls -la ~ 2>/dev/null | head -n 30
