#!/bin/bash
echo "=== Modules referencing __stack_chk_fail ==="
find ~/oppo-a31-woa/edk2-mt6765/workspace/Build/MT6765Pkg/DEBUG_GCC5/AARCH64 -name '*.dll' | sort | while read -r f; do
  if aarch64-linux-gnu-objdump -d "$f" 2>/dev/null | grep -q 'bl.*__stack_chk_fail'; then
    echo "CALLER: $(basename "$f")"
  fi
done
echo "=== Check PrePi.inf ==="
sed -n '1,30p' ~/oppo-a31-woa/edk2-mt6765/MT6765Pkg/PrePi/PeiUniCore.inf
echo "=== Check PlatformBootManagerLib.inf ==="
sed -n '35,55p' ~/oppo-a31-woa/edk2-mt6765/MT6765Pkg/Library/PlatformBootManagerLib/PlatformBootManagerLib.inf
echo "=== Check tools_def for stack-protector or GCC5 ==="
grep -rn 'fstack' ~/oppo-a31-woa/edk2-mt6765/edk2/BaseTools/Conf/tools_def.txt 2>/dev/null | head -n 10
