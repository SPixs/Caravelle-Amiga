| fastrsa_68k.s: fastrsa_row for the 68020 (GNU as, MIT syntax).
|
| uint32_t fastrsa_row(uint32_t *r, const uint32_t *a, uint32_t k, int n);     r[0 .. n - 1] += a[0 .. n - 1] k, returns the carry
| Eight products a turn, 128 bytes: the loop stays in the 256-byte cache of the 68020. The first turn is entered part way.
    .text
    .even
    .globl _fastrsa_row
_fastrsa_row:
    movem.l %d2-%d5,-(%sp)
    movem.l 20(%sp),%a0-%a1
    movem.l 28(%sp),%d4-%d5      | k, n
    moveq #0,%d2                 | the carry
    moveq #0,%d3
    move.l %d5,%d0
    neg.l %d0
    and.l #7,%d0                 | products to skip in the first turn
    addq.l #7,%d5
    lsr.l #3,%d5                 | turns
    beq.w .Lend
    subq.l #1,%d5
    lsl.l #4,%d0                 | 16 bytes each
    jmp .Lrow(%pc,%d0.l)
.Lrow:
    .rept 8
    move.l (%a1)+,%d0
    mulu.l %d4,%d1:%d0
    add.l %d2,%d0
    addx.l %d3,%d1
    add.l %d0,(%a0)+
    addx.l %d3,%d1
    move.l %d1,%d2
    .endr
    dbf %d5,.Lrow
.Lend:
    move.l %d2,%d0
    movem.l (%sp)+,%d2-%d5
    rts
