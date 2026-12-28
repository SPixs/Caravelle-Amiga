#!/usr/bin/env python3
"""Generate ecfast68k_mul.s: ecfast_mul and ecfast_sqr in 68020 assembly (see ecfast.h).

    python3 ecfast68k_mul.py > ecfast68k_mul.s

Unrolled for nw = 8 and 12 (P-256, X25519 and P-384), with a generic loop for other sizes. The squares and the loop were
checked against the C versions of ecfast.c on 172,400 cases on an emulated 68020, the products of version 2.4 on
2,000, and both by test_ecfast.c and test_fast25519.c."""
import sys
R = ["%d5", "%d6", "%d7"]

def comba(h):
    """(A0)+ = a b on h words: a in registers, b at (A2). D3 = 0; D4 is left alone."""
    held = {4: ["%a3", "%a4", "%a5", "%a6"], 6: ["%d2", "%a1", "%a3", "%a4", "%a5", "%a6"]}[h]
    o = ["    movem.l (%a1)," + "/".join(held)]
    lo, mid, hi = R
    for k in range(2 * h - 1):
        for i in range(max(0, k - h + 1), min(k, h - 1) + 1):
            j = 4 * (k - i)
            if k == 0:
                o += [f"    move.l {held[0]},{lo}", f"    mulu.l (%a2),{mid}:{lo}", f"    moveq #0,{hi}"]
                continue
            o += [f"    move.l {held[i]},%d0", f"    mulu.l {j}(%a2),%d1:%d0", f"    add.l %d0,{lo}", f"    addx.l %d1,{mid}"]
            if k < 2 * h - 2:
                o.append(f"    addx.l %d3,{hi}")
        o.append(f"    move.l {lo},(%a0)+")
        if k < 2 * h - 2:
            o.append(f"    moveq #0,{lo}")
        lo, mid, hi = mid, hi, lo
    return o + [f"    move.l {lo},(%a0)+"]


def distance(h, arg, back):
    """(A0)+ = |x0 - x1| for the halves of the argument at arg(SP) (x1 - x0 if back); D1 = 0, or -1 if it was negative."""
    o = [f"    move.l {arg}(%sp),%a1", f"    lea {4 * h}(%a1),%a2"]
    if back:
        o.append("    exg %a1,%a2")
    for i in range(h):
        o += ["    move.l (%a1)+,%d0", f"    sub{'x' if i else ''}.l " + ("%d1,%d0" if i else "(%a2)+,%d0")]
        if i:
            o.insert(-1, "    move.l (%a2)+,%d1")
        o.append("    move.l %d0,(%a0)+")
    o += ["    subx.l %d1,%d1", f"    lea {-4 * h}(%a0),%a0", "    move.l %d1,%d2", "    add.l %d2,%d2"]      # X = the sign
    for i in range(h):
        o += ["    move.l (%a0),%d0", "    eor.l %d1,%d0", "    addx.l %d3,%d0", "    move.l %d0,(%a0)+"]
    return o


def mul_karatsuba(nw):
    """Three products of half the size: a b = L + B (L + H + (a0 - a1) (b1 - b0)) + B^2 H. No branch on a value."""
    h = nw // 2
    frame = 16 * h                               # the middle product, then the two distances
    r, a, b = (48 + frame + 4 * k for k in range(3))
    o = ["    movem.l %d2-%d7/%a2-%a6,-(%sp)", f"    lea {-frame}(%sp),%sp", "    moveq #0,%d3",
         f"    movem.l {r}(%sp),%a0-%a2"] + comba(h)
    o += [f"    movem.l {a}(%sp),%a1-%a2", f"    lea {4 * h}(%a1),%a1", f"    lea {4 * h}(%a2),%a2"] + comba(h)
    o += [f"    lea {8 * h}(%sp),%a0"] + distance(h, a, False) + ["    move.l %d1,%d4"]
    o += distance(h, b, True) + ["    eor.l %d1,%d4"]                                    # D4: the sign of the middle product
    o += ["    move.l %sp,%a0", f"    lea {8 * h}(%sp),%a1", f"    lea {12 * h}(%sp),%a2"] + comba(h)
    o += [f"    move.l {r}(%sp),%a0"] + [f"    lea {4 * h * k}(%a0),%a{k}" for k in (1, 2, 3)]
    # r1 = r2 = L1 + H0, then + L0 and + H1. D5: what is due at r2, D6: at r3.
    for i in range(h):
        x = "x" if i else ""
        o += ["    move.l (%a1),%d0", "    move.l (%a2),%d1", f"    add{x}.l %d1,%d0", "    move.l %d0,(%a1)+", "    move.l %d0,(%a2)+"]
    o += ["    subx.l %d5,%d5", "    neg.l %d5", "    move.l %d5,%d6", f"    lea {-4 * h}(%a1),%a1", f"    lea {-4 * h}(%a2),%a2"]
    for left, right, due in (("%a1", "%a0", "%d5"), ("%a2", "%a3", "%d6")):
        for i in range(h):
            x = "x" if i else ""
            o += [f"    move.l ({left}),%d0", f"    move.l ({right})+,%d1", f"    add{x}.l %d1,%d0", f"    move.l %d0,({left})+"]
        o.append(f"    addx.l %d3,{due}")
    o += [f"    lea {-4 * h}(%a1),%a1", f"    lea {-4 * h}(%a2),%a2", f"    lea {-4 * h}(%a3),%a3", "    move.l %sp,%a0",
          "    move.l %d4,%d0", "    add.l %d0,%d0"]                                      # X = the sign: -M = ~M + 1
    for i in range(2 * h):
        o += ["    move.l (%a0)+,%d0", "    eor.l %d4,%d0", "    move.l (%a1),%d1", "    addx.l %d0,%d1", "    move.l %d1,(%a1)+"]
    o += ["    addx.l %d4,%d6", "    add.l %d5,(%a2)+"]
    for i in range(1, h):
        o += ["    move.l (%a2),%d0", "    addx.l %d3,%d0", "    move.l %d0,(%a2)+"]
    o += ["    addx.l %d3,%d6", "    add.l %d6,(%a3)+"]
    for i in range(1, h):
        o += ["    move.l (%a3),%d0", "    addx.l %d3,%d0", "    move.l %d0,(%a3)+"]
    return o + [f"    lea {frame}(%sp),%sp", "    movem.l (%sp)+,%d2-%d7/%a2-%a6", "    rts"]


def sqr_unrolled(nw):
    o = []
    o.append("    movem.l %d2-%d7,-(%sp)")
    o.append("    movem.l 28(%sp),%a0-%a1")      # r, a
    o.append("    moveq #0,%d3")
    lo, mid, hi = 0, 1, 2
    nc = 2 * nw - 1
    for k in range(nc):
        last = (k == nc - 1)
        cross = [(i, k - i) for i in range(nw) if i < k - i < nw]
        if k == 0:
            o.append("    move.l (%a1),%d5")
            o.append("    mulu.l %d5,%d6:%d5")
            o.append("    moveq #0,%d7")
        else:
            for (i, j) in cross:
                o.append(f"    move.l {4*i}(%a1),%d0")
                o.append(f"    mulu.l {4*j}(%a1),%d1:%d0")
                for _ in range(2):
                    o.append(f"    add.l %d0,{R[lo]}")
                    o.append(f"    addx.l %d1,{R[mid]}")
                    o.append(f"    addx.l %d3,{R[hi]}")
            if k % 2 == 0:
                m = k // 2
                o.append(f"    move.l {4*m}(%a1),%d0")
                o.append("    mulu.l %d0,%d1:%d0")
                o.append(f"    add.l %d0,{R[lo]}")
                o.append(f"    addx.l %d1,{R[mid]}")
                if not last:
                    o.append(f"    addx.l %d3,{R[hi]}")
        o.append(f"    move.l {R[lo]},{4*k}(%a0)")
        if last:
            o.append(f"    move.l {R[mid]},{4*(k+1)}(%a0)")
        else:
            o.append(f"    moveq #0,{R[lo]}")
            lo, mid, hi = mid, hi, lo
    o.append("    movem.l (%sp)+,%d2-%d7")
    o.append("    rts")
    return o

HEAD = """| ecfast68k_mul.s: ecfast_mul and ecfast_sqr for the 68020 (GNU as, MIT syntax). Generated by ecfast68k_mul.py:
| do not edit.
|
| void ecfast_mul(uint32_t *r, const uint32_t *a, const uint32_t *b, int nw);   r (2 nw words) = a b
| void ecfast_sqr(uint32_t *r, const uint32_t *a, int nw);                      r (2 nw words) = a^2
| Product scanning (Comba) with a 96-bit accumulator in D5/D6/D7, whose roles rotate from one column to the next
| (no moves): MULU.L 32x32->64 then ADD/ADDX/ADDX. nw = 8 and 12 are fully unrolled, the product as three products of
| half the size (Karatsuba); other sizes use a loop (mul), and the square then calls mul(r, a, a, nw). Square: each cross product
| once, added twice, then a[k/2]^2 on even columns. Arguments on the stack; D2-D7 and A2-A6 preserved.
    .text
    .even
    .globl _ecfast_mul
    .globl _ecfast_sqr
"""

def main():
    o = [HEAD]
    o.append("_ecfast_mul:")
    o.append("    move.l 16(%sp),%d0")
    o.append("    moveq #8,%d1")
    o.append("    cmp.l %d0,%d1")
    o.append("    beq.w .Lmul8")
    o.append("    moveq #12,%d1")
    o.append("    cmp.l %d0,%d1")
    o.append("    beq.w .Lmul12")
    o.append("    bra.w .Lmulg")
    for nw in (8, 12):
        o.append(f".Lmul{nw}:")
        o += mul_karatsuba(nw)
    o.append("_ecfast_sqr:")
    o.append("    move.l 12(%sp),%d0")
    o.append("    moveq #8,%d1")
    o.append("    cmp.l %d0,%d1")
    o.append("    beq.w .Lsqr8")
    o.append("    moveq #12,%d1")
    o.append("    cmp.l %d0,%d1")
    o.append("    beq.w .Lsqr12")
    o.append("    | other sizes: mul(r, a, a, nw)")
    o.append("    move.l 8(%sp),%d1")
    o.append("    move.l %d0,-(%sp)")
    o.append("    move.l %d1,-(%sp)")
    o.append("    move.l %d1,-(%sp)")
    o.append("    move.l 16(%sp),-(%sp)")
    o.append("    bsr.w _ecfast_mul")
    o.append("    lea 16(%sp),%sp")
    o.append("    rts")
    for nw in (8, 12):
        o.append(f".Lsqr{nw}:")
        o += sqr_unrolled(nw)
    # generic loop
    o.append(GENERIC)
    sys.stdout.write("\n".join(o) + "\n")

GENERIC = """| ---- generic loop (any nw >= 1): the same method ----
.Lmulg:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    movem.l 48(%sp),%a0-%a2      | r, a, b
    move.l 60(%sp),%d4           | nw
    moveq #0,%d3
    moveq #0,%d5
    moveq #0,%d6
    moveq #0,%d7
    movea.l %a2,%a3
    move.l %d4,%d0
    lsl.l #2,%d0
    lea (%a2,%d0.l),%a5          | a5 = b + 4 nw
    lea -4(%a1,%d0.l),%a6        | a6 = a + 4 (nw-1)
    addq.l #4,%a3                | a3 = b + 4 (k + 1) for k = 0
    moveq #0,%d4                 | d4 = (terms in the column) - 1
.Lcol:
    move.w %d4,%d2
    movea.l %a1,%a4
    movea.l %a3,%a2
.Lin:
    move.l (%a4)+,%d0
    mulu.l -(%a2),%d1:%d0
    add.l %d0,%d5
    addx.l %d1,%d6
    addx.l %d3,%d7
    dbf %d2,.Lin
    move.l %d5,(%a0)+
    move.l %d6,%d5
    move.l %d7,%d6
    moveq #0,%d7
    cmpa.l %a6,%a1
    beq.s .Lfin
    cmpa.l %a5,%a3
    beq.s .Lph2
    addq.l #4,%a3
    addq.w #1,%d4
    bra.s .Lcol
.Lph2:
    addq.l #4,%a1
    subq.w #1,%d4
    bra.s .Lcol
.Lfin:
    move.l %d5,(%a0)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
"""
main()
