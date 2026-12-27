#!/bin/bash
set -euo pipefail

BUILD_ROOT="$HOME/oppo-a31-woa/edk2-mt6765"
SRC_WIN="/mnt/c/Users/Unrealmac/oppo-a31-woa/edk2-mt6765"

mkdir -p "$BUILD_ROOT"
# Sync our Oppo A31 port tree to native ext4 (preserve cloned edk2/edk2-platforms if present)
rsync -a --exclude='edk2' --exclude='edk2-platforms' --exclude='workspace/Build' "$SRC_WIN/" "$BUILD_ROOT/"

# Normalize CRLF -> LF on shell scripts and python tools so bash executes cleanly
find "$BUILD_ROOT" -maxdepth 2 -type f \( -name '*.sh' -o -name '*.py' \) -exec sed -i 's/\r$//' {} +
chmod +x "$BUILD_ROOT"/*.sh "$BUILD_ROOT"/tools/*.py

cd "$BUILD_ROOT"

if [ ! -d edk2/.git ]; then
  echo "==> Cloning tianocore/edk2 (edk2-stable202302, shallow)..."
  git clone --depth 1 -b edk2-stable202302 --recurse-submodules --shallow-submodules \
    https://github.com/tianocore/edk2.git edk2
fi

if [ ! -d edk2-platforms/.git ]; then
  echo "==> Cloning tianocore/edk2-platforms (shallow)..."
  git clone --depth 1 https://github.com/tianocore/edk2-platforms.git edk2-platforms
fi

echo "==> Checking python3 & gcc versions ==="
python3 --version
gcc --version | head -n 1
aarch64-linux-gnu-gcc --version | head -n 1
iasl -v | head -n 3
echo "==> READY TO BUILD BASETOOLS ==="
