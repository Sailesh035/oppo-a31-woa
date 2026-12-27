/* Minimal position-independent AArch64 bare-metal bring-up probe for Oppo A31 (MT6765).
 * Proves: (1) LK jumps into our image, (2) paints MAGENTA if FB found in FDT/OVL0,
 *         (3) waits ~2s, then triggers PSCI SYSTEM_RESET (+ MTK WDT SWRST fallback).
 */
.section .text
.global _start
_start:
    /* Standard Linux ARM64 Image header (64 bytes) */
    b       _real_entry          /* 0x00: code0 */
    .long   0                    /* 0x04: code1 */
    .quad   0x00080000           /* 0x08: text_offset (valid 512 KiB) */
    .quad   0x00010000           /* 0x10: image_size (64 KiB) */
    .quad   0x0000000A           /* 0x18: flags (LE, 4K pages, anywhere) */
    .quad   0                    /* 0x20: res2 */
    .quad   0                    /* 0x28: res3 */
    .quad   0                    /* 0x30: res4 */
    .ascii  "ARM\x64"            /* 0x38: magic */
    .long   0                    /* 0x3C: res5 */

_real_entry:
    /* Save LK's FDT pointer (x0) in x19 */
    mov     x19, x0

    /* Disable interrupts */
    msr     daifset, #0xF

    /* Disable MTK WDT (0x10007000): (val & ~1) | 0x22000000 */
    movz    x9, #0x7000
    movk    x9, #0x1000, lsl #16
    ldr     w10, [x9]
    bic     w10, w10, #1
    movz    w11, #0x2200, lsl #16
    orr     w10, w10, w11
    str     w10, [x9]

    /* Write alive signature 0xDEADBEEF + x19 (FDT base) to ram_console 0x47C80000 */
    movz    x9, #0x0000
    movk    x9, #0x47C8, lsl #16
    movz    w10, #0xBEEF
    movk    w10, #0xDEAD, lsl #16
    str     w10, [x9, #0]
    str     x19, [x9, #8]

    /* Read live FB base from DISP_OVL0 (0x1400B000 + 0xF40) -> paint 720*1600*4 if in DRAM */
    movz    x9, #0xBF40
    movk    x9, #0x1400, lsl #16
    ldr     w10, [x9]
    str     w10, [x9]            /* keep intact? no, read-only */
    /* Check 0x40000000 <= w10 < 0xC0000000 */
    movz    w11, #0x4000, lsl #16
    cmp     w10, w11
    b.lo    _try_ovl2l
    movz    w11, #0xC000, lsl #16
    cmp     w10, w11
    b.hs    _try_ovl2l
    mov     x20, x10
    b       _paint_fb

_try_ovl2l:
    movz    x9, #0xCF40
    movk    x9, #0x1400, lsl #16
    ldr     w10, [x9]
    movz    w11, #0x4000, lsl #16
    cmp     w10, w11
    b.lo    _try_fallback_delay
    movz    w11, #0xC000, lsl #16
    cmp     w10, w11
    b.hs    _try_fallback_delay
    mov     x20, x10

_paint_fb:
    /* Paint ~4.5 MB bright MAGENTA (0x00FF00FF) */
    movz    w12, #0x00FF
    movk    w12, #0x00FF, lsl #16
    movz    x13, #0x0000
    movk    x13, #0x0048, lsl #16   /* 0x480000 bytes (736*1600*4 = 0x47E000) */
    mov     x14, x20
_fill:
    str     w12, [x14], #4
    subs    x13, x13, #4
    b.ne    _fill
    dsb     sy

_try_fallback_delay:
    /* Wait ~2 seconds on Cortex-A53 */
    movz    x15, #0x0000
    movk    x15, #0x1800, lsl #16
_wait:
    subs    x15, x15, #1
    b.ne    _wait

    /* PSCI SYSTEM_RESET (0x84000009) */
    movz    x0, #0x0009
    movk    x0, #0x8400, lsl #16
    smc     #0

    /* Fallback: MTK WDT software reset (0x10007014 = 0x1209) */
    movz    x9, #0x7014
    movk    x9, #0x1000, lsl #16
    movz    w10, #0x1209
    str     w10, [x9]

_dead:
    b       _dead
