.section .text
.global _start
_start:
    b       _real_entry
    .long   0
    .quad   0x00080000           /* text_offset */
    .quad   0x00010000           /* image_size */
    .quad   0x0000000A           /* flags */
    .quad   0
    .quad   0
    .quad   0
    .ascii  "ARM\x64"
    .long   0

_real_entry:
    /* ZERO memory reads/writes. Just immediate PSCI SYSTEM_RESET (0x84000009). */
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
