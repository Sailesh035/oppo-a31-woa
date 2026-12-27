#!/usr/bin/env python3
"""Make DefaultExceptionHandler print compact crash summary + OppoA31BootInfo on one screen."""
import pathlib

p = pathlib.Path.home() / "oppo-a31-woa/edk2-mt6765/edk2/ArmPkg/Library/DefaultExceptionHandlerLib/AArch64/DefaultExceptionHandler.c"
text = p.read_text(encoding="utf-8")

# 1. Disable V0..V31 spam and stack dump spam so ESR/FAR/ELR/DescribeExceptionSyndrome never scroll off!
if "OPPO_A31_COMPACT_DUMP" not in text:
    text = text.replace(
        '  DEBUG ((DEBUG_ERROR, "\\n  V0 0x%016lx %016lx   V1 0x%016lx %016lx\\n",',
        '  /* OPPO_A31_COMPACT_DUMP */\n#if 0\n  DEBUG ((DEBUG_ERROR, "\\n  V0 0x%016lx %016lx   V1 0x%016lx %016lx\\n",',
    )
    text = text.replace(
        '  DEBUG ((DEBUG_ERROR, "\\n  SP 0x%016lx  ELR 0x%016lx  SPSR 0x%08lx  FPSR 0x%08lx\\n ESR 0x%08lx          FAR 0x%016lx\\n",',
        '#endif\n  DEBUG ((DEBUG_ERROR, "\\n  SP 0x%016lx  ELR 0x%016lx  SPSR 0x%08lx  FPSR 0x%08lx\\n ESR 0x%08lx          FAR 0x%016lx\\n",',
    )
    text = text.replace(
        '  DEBUG ((DEBUG_ERROR, "\\nStack dump:\\n"));',
        '#if 0\n  DEBUG ((DEBUG_ERROR, "\\nStack dump:\\n"));',
    )
    text = text.replace(
        '  ASSERT (FALSE);',
        '#endif\n  {\n    volatile UINT32 *bi = (volatile UINT32 *)(UINTN)0x47C80000ULL;\n    DEBUG ((DEBUG_ERROR, "\\nOPPO_BI: magic=%08x stg=%u fdt=%08x%08x fb=%08x%08x sz=%x %ux%u str=%u src=%u el=%u wdt=%08x ovl=%x/%x\\n",\n      bi[0], bi[1], bi[3], bi[2], bi[5], bi[4], bi[6], bi[7], bi[8], bi[9], bi[10], bi[11], bi[12], bi[13], bi[14]));\n  }\n  ASSERT (FALSE);',
    )
    p.write_text(text, encoding="utf-8")
    print("Patched DefaultExceptionHandler.c OK")
else:
    print("Already patched")
