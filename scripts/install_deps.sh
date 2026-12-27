#!/bin/bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y uuid-dev acpica-tools nasm mkbootimg rsync python3-distutils 2>/dev/null || \
  apt-get install -y uuid-dev acpica-tools nasm mkbootimg rsync
echo "=== INSTALL DONE ==="
which iasl nasm mkbootimg aarch64-linux-gnu-gcc rsync
