#!/usr/bin/env python3
"""Patch BaseStackCheckGcc.c to print exact return address + halt instead of looping with bogus %a."""
import pathlib

p = pathlib.Path.home() / "oppo-a31-woa/edk2-mt6765/edk2/MdePkg/Library/BaseStackCheckLib/BaseStackCheckGcc.c"
t = p.read_text(encoding="utf-8")
if "STACK_CHECK_PATCHED" in t:
    print("Already patched")
else:
    old = '  DEBUG ((DEBUG_ERROR, "STACK FAULT: Buffer Overflow in function %a.\\n", __builtin_return_address (0)));'
    new = (
        '  /* STACK_CHECK_PATCHED */\n'
        '  VOID *Caller = __builtin_return_address (0);\n'
        '  DEBUG ((DEBUG_ERROR, "STACK FAULT: Buffer Overflow at 0x%p\\n", Caller));\n'
        '  CpuDeadLoop ();'
    )
    assert old in t, "pattern not found!"
    p.write_text(t.replace(old, new, 1), encoding="utf-8")
    print("Patched BaseStackCheckGcc.c OK")
