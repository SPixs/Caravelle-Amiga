| gcmfast_68k.s: the two loops of gcmfast.c for the 68020 (GNU as, MIT syntax). Their C twins are there.
    .text
| One byte of a column: the entry of byte \first of \s, then a turn of 8 bits to make room for the next.
.macro ENTRY s, first
    bfextu \s{#\first:#8},%d6
    move.l (%a0,%d6.l*4),%d5
    eor.l %d5,%d4
.endm
| A column of a round into d4, with its key. d6 stays below 256.
.macro COLUMN a, b, c, d
    move.b \d,%d6
    move.l (%a0,%d6.l*4),%d4
    ror.l #8,%d4
    ENTRY \c, 16
    ror.l #8,%d4
    ENTRY \b, 8
    ror.l #8,%d4
    ENTRY \a, 0
    move.l (%a1)+,%d5
    eor.l %d5,%d4
.endm
| A column of the last round: S(x) is the second byte of an entry. It goes straight into the data.
.macro LAST a, b, c, d
    bfextu \a{#0:#8},%d6
    move.b 1(%a0,%d6.l*4),%d4
    lsl.l #8,%d4
    bfextu \b{#8:#8},%d6
    move.b 1(%a0,%d6.l*4),%d4
    lsl.l #8,%d4
    bfextu \c{#16:#8},%d6
    move.b 1(%a0,%d6.l*4),%d4
    lsl.l #8,%d4
    move.b \d,%d6
    move.b 1(%a0,%d6.l*4),%d4
    move.l (%a1)+,%d5
    eor.l %d5,%d4
    eor.l %d4,(%a5)+
.endm

| void gcmfast_ctr_blocks(const uint32_t *keys, unsigned rounds, uint32_t counter[4], void *data, unsigned long blocks);
    .even
    .globl _gcmfast_ctr_blocks
_gcmfast_ctr_blocks:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l 60(%sp),%a5           | data
    tst.l 64(%sp)
    beq.w .Lctr_end
    lea _gcmfast_round,%a0
    moveq #0,%d6
.Lblock:
    move.l 48(%sp),%a1           | the keys
    move.l 56(%sp),%a6           | the counter
    movem.l (%a6),%d0-%d3
    addq.l #1,12(%a6)
    move.l (%a1)+,%d5
    eor.l %d5,%d0
    move.l (%a1)+,%d5
    eor.l %d5,%d1
    move.l (%a1)+,%d5
    eor.l %d5,%d2
    move.l (%a1)+,%d5
    eor.l %d5,%d3
    move.l 52(%sp),%d7
    subq.l #2,%d7                | all but the last one, for dbf
.Lround:
    COLUMN %d0, %d1, %d2, %d3
    move.l %d4,%a2
    COLUMN %d1, %d2, %d3, %d0
    move.l %d4,%a3
    COLUMN %d2, %d3, %d0, %d1
    move.l %d4,%a4
    COLUMN %d3, %d0, %d1, %d2
    move.l %a2,%d0
    move.l %a3,%d1
    move.l %a4,%d2
    move.l %d4,%d3
    dbf %d7,.Lround
    LAST %d0, %d1, %d2, %d3
    LAST %d1, %d2, %d3, %d0
    LAST %d2, %d3, %d0, %d1
    LAST %d3, %d0, %d1, %d2
    subq.l #1,64(%sp)
    bne.w .Lblock
.Lctr_end:
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

| One byte of the block, from its last: z / x^8, what left comes back at the front, plus the multiple of the byte.
.macro BYTE
    moveq #0,%d4
    move.b %d3,%d4
    move.b %d2,%d3
    ror.l #8,%d3
    move.b %d1,%d2
    ror.l #8,%d2
    move.b %d0,%d1
    ror.l #8,%d1
    lsr.l #8,%d0
    move.w (%a2,%d4.l*2),%d4
    swap %d4
    eor.l %d4,%d0
    moveq #0,%d4
    move.b -(%a1),%d4
    lsl.w #4,%d4
    lea (%a0,%d4.l),%a3
    move.l (%a3)+,%d5
    eor.l %d5,%d0
    move.l (%a3)+,%d5
    eor.l %d5,%d1
    move.l (%a3)+,%d5
    eor.l %d5,%d2
    move.l (%a3),%d5
    eor.l %d5,%d3
.endm

| void gcmfast_ghash_blocks(const uint32_t multiple[256][4], uint32_t y[4], const void *data, unsigned long blocks);
    .even
    .globl _gcmfast_ghash_blocks
_gcmfast_ghash_blocks:
    movem.l %d2-%d7/%a2-%a5,-(%sp)
    lea -16(%sp),%sp             | the block, plus z
    movem.l 60(%sp),%a0/%a4-%a5  | multiples, y, data
    move.l 72(%sp),%d7
    beq.w .Lghash_end
    lea _gcmfast_reduce,%a2
    movem.l (%a4),%d0-%d3
.Lghash:
    move.l (%a5)+,%d4
    eor.l %d4,%d0
    move.l (%a5)+,%d4
    eor.l %d4,%d1
    move.l (%a5)+,%d4
    eor.l %d4,%d2
    move.l (%a5)+,%d4
    eor.l %d4,%d3
    movem.l %d0-%d3,(%sp)
    lea 15(%sp),%a1
    moveq #0,%d4
    move.b %d3,%d4               | the last byte: nothing to shift yet
    lsl.w #4,%d4
    movem.l (%a0,%d4.l),%d0-%d3
    moveq #14,%d6
.Lbyte:
    BYTE
    dbf %d6,.Lbyte
    subq.l #1,%d7
    bne.s .Lghash
    movem.l %d0-%d3,(%a4)
.Lghash_end:
    lea 16(%sp),%sp
    movem.l (%sp)+,%d2-%d7/%a2-%a5
    rts
